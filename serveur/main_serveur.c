#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>
#include <semaphore.h>
#include <openssl/sha.h>
#include <openssl/rand.h>

#define JOUEURS_SIMULTANES 20
#define MAX_TOURNOIS 10
#define MAX_JOUEURS_TOURNOI 16
#define MAX_COMPTES 100
#define MAX_FD 1024
#define MAX_SPECTATEURS 50
#define MAX_PARTIES 20
#define MAX_HISTORIQUE 500
#define TCP_PORT 8081
#define UDP_PORT 8082

static const char* get_pepper(void) {
    const char* env_pepper = getenv("CHESS_PEPPER");
    return (env_pepper != NULL && env_pepper[0] != '\0') ? env_pepper : "default_dev_pepper";
}

typedef struct {
    int actif;
    char joueur_blanc[32];
    char joueur_noir[32];
    char historique[MAX_HISTORIQUE][64];
    int nb_coups;
    struct sockaddr_in spectateurs[MAX_SPECTATEURS];
    int nb_spectateurs;
    pthread_mutex_t mutex;
} PartieEnCours;

PartieEnCours liste_parties[MAX_PARTIES];
pthread_mutex_t mutex_parties = PTHREAD_MUTEX_INITIALIZER;

int server_sock_udp;

typedef struct {
    int client_sock;
} ArgsWorker;

void* workers(void* arg);

typedef struct {
    char login[32];
    char hash[65];
    char salt[33];
    int wins;
    int losses;
} Compte;

Compte comptes[MAX_COMPTES];
int nb_comptes = 0;
pthread_mutex_t mutex_comptes = PTHREAD_MUTEX_INITIALIZER;
char pseudos_actifs[MAX_FD][32];

void generer_salt(char* salt_out) {
    unsigned char random_bytes[16];
    if (RAND_bytes(random_bytes, sizeof(random_bytes)) != 1) {
        perror("Erreur lors de la generation du salt");
        exit(EXIT_FAILURE);
    }
    for (int i = 0; i < 16; i++) {
        sprintf(salt_out + (i * 2), "%02x", random_bytes[i]);
    }
    salt_out[32] = '\0';
}

void generer_hash(const char* mdp, const char* salt, char* hash_out) {
    char buffer[512];
    snprintf(buffer, sizeof(buffer), "%s%s%s", mdp, salt, get_pepper());

    unsigned char hash_binaire[SHA256_DIGEST_LENGTH];
    SHA256((unsigned char*)buffer, strlen(buffer), hash_binaire);

    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++) {
        sprintf(hash_out + (i * 2), "%02x", hash_binaire[i]);
    }
    hash_out[64] = '\0';
}

void charger_comptes(void) {
    FILE *f = fopen("comptes.txt", "r");
    if (!f) return;
    while (nb_comptes < MAX_COMPTES &&
           fscanf(f, "%31s %64s %32s %d %d",
                  comptes[nb_comptes].login,
                  comptes[nb_comptes].hash,
                  comptes[nb_comptes].salt,
                  &comptes[nb_comptes].wins,
                  &comptes[nb_comptes].losses) == 5) {
        nb_comptes++;
    }
    fclose(f);
}

void sauvegarder_comptes(void) {
    FILE *f = fopen("comptes.txt", "w");
    if (!f) return;
    for (int i = 0; i < nb_comptes; i++) {
        fprintf(f, "%s %s %s %d %d\n",
                comptes[i].login,
                comptes[i].hash,
                comptes[i].salt,
                comptes[i].wins,
                comptes[i].losses);
    }
    fclose(f);
}

int gerer_login(const char* login, const char* mdp) {
    pthread_mutex_lock(&mutex_comptes);

    for (int i = 0; i < nb_comptes; i++) {
        if (strcmp(comptes[i].login, login) == 0) {
            char hash_tentative[65];
            generer_hash(mdp, comptes[i].salt, hash_tentative);

            int ok = (strcmp(comptes[i].hash, hash_tentative) == 0);
            pthread_mutex_unlock(&mutex_comptes);
            return ok;
        }
    }

    if (nb_comptes < MAX_COMPTES) {
        snprintf(comptes[nb_comptes].login, sizeof(comptes[nb_comptes].login), "%s", login);
        generer_salt(comptes[nb_comptes].salt);
        generer_hash(mdp, comptes[nb_comptes].salt, comptes[nb_comptes].hash);

        comptes[nb_comptes].wins = 0;
        comptes[nb_comptes].losses = 0;
        nb_comptes++;

        sauvegarder_comptes();
        pthread_mutex_unlock(&mutex_comptes);
        return 1;
    }

    pthread_mutex_unlock(&mutex_comptes);
    return 0;
}

void maj_stats(const char* gagnant, const char* perdant) {
    if (gagnant == NULL && perdant == NULL) return;
    pthread_mutex_lock(&mutex_comptes);
    for (int i = 0; i < nb_comptes; i++) {
        if (gagnant && strcmp(comptes[i].login, gagnant) == 0) comptes[i].wins++;
        if (perdant && strcmp(comptes[i].login, perdant) == 0) comptes[i].losses++;
    }
    sauvegarder_comptes();
    pthread_mutex_unlock(&mutex_comptes);
}

int joueur_en_attente = -1;
pthread_mutex_t mutex_matchmaking = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    int actif;
    char nom[32];
    int max_joueurs;
    int nb_inscrits;
    int sockets_joueurs[MAX_JOUEURS_TOURNOI];
    int gagnants[MAX_JOUEURS_TOURNOI];
    int nb_gagnants;
    int nb_matchs_en_cours;
    int joueurs_au_tour_actuel;
    pthread_mutex_t mutex;
    sem_t sem_depart;
} Tournoi;

Tournoi liste_tournois[MAX_TOURNOIS];
pthread_mutex_t mutex_tournois = PTHREAD_MUTEX_INITIALIZER;

void lancer_tour(int id_tournoi);

typedef struct {
    int sock_j1;
    int sock_j2;
    int id_tournoi;
} ArgsPartie;

typedef struct {
    int sock_ecoute;
    int sock_envoi;
    int* gagnant;
    int id_partie;
    pthread_mutex_t* mut_fin;
} Relais;

// Ecoute les demandes OBSERVE en UDP et synchronise les nouveaux spectateurs
void* thread_udp_ecoute(void* arg) {
    (void)arg;
    char buffer[256];
    struct sockaddr_in client_addr;
    socklen_t len = sizeof(client_addr);

    while (1) {
        int n = recvfrom(server_sock_udp, buffer, sizeof(buffer) - 1, 0,
                         (struct sockaddr*)&client_addr, &len);
        if (n > 0) {
            buffer[n] = '\0';
            int id_p;
            if (sscanf(buffer, "OBSERVE %d", &id_p) == 1) {
                if (id_p >= 0 && id_p < MAX_PARTIES && liste_parties[id_p].actif) {
                    pthread_mutex_lock(&liste_parties[id_p].mutex);

                    bool deja_present = false;
                    for (int i = 0; i < liste_parties[id_p].nb_spectateurs; i++) {
                        if (liste_parties[id_p].spectateurs[i].sin_addr.s_addr == client_addr.sin_addr.s_addr &&
                            liste_parties[id_p].spectateurs[i].sin_port == client_addr.sin_port) {
                            deja_present = true;
                            break;
                        }
                    }

                    if (!deja_present && liste_parties[id_p].nb_spectateurs < MAX_SPECTATEURS) {
                        liste_parties[id_p].spectateurs[liste_parties[id_p].nb_spectateurs++] = client_addr;

                        char msg_joueurs[80];
                        snprintf(msg_joueurs, sizeof(msg_joueurs), "PLAYERS %s %s",
                                 liste_parties[id_p].joueur_blanc, liste_parties[id_p].joueur_noir);
                        sendto(server_sock_udp, msg_joueurs, strlen(msg_joueurs), 0,
                               (struct sockaddr*)&client_addr, len);
                        usleep(10000);

                        for (int i = 0; i < liste_parties[id_p].nb_coups; i++) {
                            sendto(server_sock_udp, liste_parties[id_p].historique[i],
                                   strlen(liste_parties[id_p].historique[i]), 0,
                                   (struct sockaddr*)&client_addr, len);
                            usleep(10000);
                        }
                        printf("[Serveur UDP] Spectateur ajoute et synchronise sur la partie %d\n", id_p);
                    }
                    pthread_mutex_unlock(&liste_parties[id_p].mutex);
                }
            }
        }
    }
    return NULL;
}

void* thread_relais(void* arg) {
    Relais* r = (Relais*)arg;
    char info[256];

    struct timeval tv;
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    setsockopt(r->sock_ecoute, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);

    while (1) {
        pthread_mutex_lock(r->mut_fin);
        if (*(r->gagnant) != -1) {
            pthread_mutex_unlock(r->mut_fin);
            break;
        }
        pthread_mutex_unlock(r->mut_fin);

        int n = recv(r->sock_ecoute, info, sizeof(info) - 1, 0);
        if (n < 0) continue;

        if (n == 0) {
            pthread_mutex_lock(r->mut_fin);
            if (*(r->gagnant) == -1) *(r->gagnant) = r->sock_envoi;
            pthread_mutex_unlock(r->mut_fin);
            break;
        }

        info[n] = '\0';
        if (strncmp(info, "WIN", 3) == 0) {
            send(r->sock_envoi, info, n, 0);
            pthread_mutex_lock(r->mut_fin);
            if (*(r->gagnant) == -1) *(r->gagnant) = r->sock_ecoute;
            pthread_mutex_unlock(r->mut_fin);
            break;
        }
        if (strncmp(info, "LOSE", 4) == 0) {
            send(r->sock_envoi, "OPPONENT_RESIGNED\n", 18, 0);
            pthread_mutex_lock(r->mut_fin);
            if (*(r->gagnant) == -1) *(r->gagnant) = r->sock_envoi;
            pthread_mutex_unlock(r->mut_fin);
            break;
        }

        printf("[Partie] Message relaye : %s", info);
        send(r->sock_envoi, info, n, 0);

        if (r->id_partie != -1 && (strncmp(info, "MOVE", 4) == 0 || strncmp(info, "CHAT", 4) == 0)) {
            pthread_mutex_lock(&liste_parties[r->id_partie].mutex);

            if (strncmp(info, "MOVE", 4) == 0 && liste_parties[r->id_partie].nb_coups < MAX_HISTORIQUE) {
                int idx = liste_parties[r->id_partie].nb_coups++;
                snprintf(liste_parties[r->id_partie].historique[idx],
                         sizeof(liste_parties[r->id_partie].historique[idx]), "%s", info);
            }

            for (int i = 0; i < liste_parties[r->id_partie].nb_spectateurs; i++) {
                if (strncmp(info, "CHAT ", 5) == 0) {
                    char msg_obs[300];
                    snprintf(msg_obs, sizeof(msg_obs), "CHAT %s: %s",
                             pseudos_actifs[r->sock_ecoute], info + 5);
                    sendto(server_sock_udp, msg_obs, strlen(msg_obs), 0,
                           (struct sockaddr*)&liste_parties[r->id_partie].spectateurs[i],
                           sizeof(struct sockaddr_in));
                } else {
                    sendto(server_sock_udp, info, n, 0,
                           (struct sockaddr*)&liste_parties[r->id_partie].spectateurs[i],
                           sizeof(struct sockaddr_in));
                }
            }
            pthread_mutex_unlock(&liste_parties[r->id_partie].mutex);
        }
    }

    tv.tv_sec = 0;
    setsockopt(r->sock_ecoute, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
    return NULL;
}

static int jouer_partie(int sock_blanc, int sock_noir) {
    int id_partie = -1;
    pthread_mutex_lock(&mutex_parties);
    for (int i = 0; i < MAX_PARTIES; i++) {
        if (liste_parties[i].actif == 0) {
            id_partie = i;
            liste_parties[i].actif = 1;
            liste_parties[i].nb_coups = 0;
            liste_parties[i].nb_spectateurs = 0;
            snprintf(liste_parties[i].joueur_blanc, sizeof(liste_parties[i].joueur_blanc),
                     "%s", pseudos_actifs[sock_blanc]);
            snprintf(liste_parties[i].joueur_noir, sizeof(liste_parties[i].joueur_noir),
                     "%s", pseudos_actifs[sock_noir]);
            pthread_mutex_init(&liste_parties[i].mutex, NULL);
            break;
        }
    }
    pthread_mutex_unlock(&mutex_parties);

    int gagnant = -1;
    pthread_mutex_t mut_fin = PTHREAD_MUTEX_INITIALIZER;

    Relais rb = {
        .sock_ecoute = sock_blanc, .sock_envoi = sock_noir,
        .gagnant = &gagnant, .id_partie = id_partie, .mut_fin = &mut_fin
    };

    Relais rn = {
        .sock_ecoute = sock_noir, .sock_envoi = sock_blanc,
        .gagnant = &gagnant, .id_partie = id_partie, .mut_fin = &mut_fin
    };

    pthread_t tb, tn;
    pthread_create(&tb, NULL, thread_relais, &rb);
    pthread_create(&tn, NULL, thread_relais, &rn);

    pthread_join(tb, NULL);
    pthread_join(tn, NULL);

    if (id_partie != -1) {
        pthread_mutex_lock(&mutex_parties);
        for (int i = 0; i < liste_parties[id_partie].nb_spectateurs; i++) {
            sendto(server_sock_udp, "END_GAME", 8, 0,
                   (struct sockaddr*)&liste_parties[id_partie].spectateurs[i],
                   sizeof(struct sockaddr_in));
        }
        liste_parties[id_partie].actif = 0;
        pthread_mutex_unlock(&mutex_parties);
    }

    return gagnant;
}

void* thread_partie_tournoi(void* arg) {
    ArgsPartie *a = (ArgsPartie*)arg;
    int sock_j1 = a->sock_j1;
    int sock_j2 = a->sock_j2;
    int id_tournoi = a->id_tournoi;
    free(a);
    pthread_detach(pthread_self());

    int sock_blanc, sock_noir;
    if (rand() % 2 == 0) {
        sock_blanc = sock_j1;
        sock_noir = sock_j2;
    } else {
        sock_blanc = sock_j2;
        sock_noir = sock_j1;
    }

    char msg_b[64], msg_n[64];
    snprintf(msg_b, sizeof(msg_b), "MATCH_FOUND BLANC %s\n", pseudos_actifs[sock_noir]);
    snprintf(msg_n, sizeof(msg_n), "MATCH_FOUND NOIR %s\n", pseudos_actifs[sock_blanc]);

    send(sock_blanc, msg_b, strlen(msg_b), 0);
    send(sock_noir, msg_n, strlen(msg_n), 0);
    printf("[Tournoi %d] Partie : blanc=%d noir=%d\n", id_tournoi, sock_blanc, sock_noir);

    int gagnant = jouer_partie(sock_blanc, sock_noir);
    int perdant = (gagnant == sock_blanc) ? sock_noir : sock_blanc;

    if (gagnant == sock_blanc) maj_stats(pseudos_actifs[sock_blanc], pseudos_actifs[sock_noir]);
    else if (gagnant == sock_noir) maj_stats(pseudos_actifs[sock_noir], pseudos_actifs[sock_blanc]);

    if (gagnant == -1) {
        close(sock_j1);
        close(sock_j2);
        return NULL;
    }

    printf("[Tournoi %d] Gagnant socket %d\n", id_tournoi, gagnant);

    int nb_joueurs_tour = liste_tournois[id_tournoi].joueurs_au_tour_actuel;
    int rang = 9;
    if (nb_joueurs_tour == 2) rang = 2;
    else if (nb_joueurs_tour == 4) rang = 3;
    else if (nb_joueurs_tour == 8) rang = 5;

    char msg_elimination[64];
    snprintf(msg_elimination, sizeof(msg_elimination), "TOURNAMENT_RANK %d\n", rang);
    send(perdant, msg_elimination, strlen(msg_elimination), 0);

    ArgsWorker *aw_p = malloc(sizeof(ArgsWorker));
    aw_p->client_sock = perdant;
    pthread_t tp;
    pthread_create(&tp, NULL, workers, aw_p);

    pthread_mutex_lock(&liste_tournois[id_tournoi].mutex);
    liste_tournois[id_tournoi].gagnants[liste_tournois[id_tournoi].nb_gagnants++] = gagnant;
    liste_tournois[id_tournoi].nb_matchs_en_cours--;
    int tous_finis = (liste_tournois[id_tournoi].nb_matchs_en_cours == 0);
    int nb_gagnants = liste_tournois[id_tournoi].nb_gagnants;
    pthread_mutex_unlock(&liste_tournois[id_tournoi].mutex);

    if (tous_finis) {
        if (nb_gagnants == 1) {
            printf("[Tournoi %d] CHAMPION socket %d!\n", id_tournoi, gagnant);
            send(gagnant, "TOURNAMENT_WINNER\n", 18, 0);
            ArgsWorker *aw_g = malloc(sizeof(ArgsWorker));
            aw_g->client_sock = gagnant;
            pthread_t tg;
            pthread_create(&tg, NULL, workers, aw_g);

            pthread_mutex_lock(&mutex_tournois);
            liste_tournois[id_tournoi].actif = 0;
            pthread_mutex_unlock(&mutex_tournois);
        } else {
            send(gagnant, "TOURNAMENT_WAIT\n", 16, 0);
            printf("[Tournoi %d] Tour suivant avec %d joueurs.\n", id_tournoi, nb_gagnants);
            lancer_tour(id_tournoi);
        }
    } else {
        send(gagnant, "TOURNAMENT_WAIT\n", 16, 0);
    }

    return NULL;
}

void* thread_partie_classique(void* arg) {
    ArgsPartie *a = (ArgsPartie*)arg;
    int sock_j1 = a->sock_j1;
    int sock_j2 = a->sock_j2;
    free(a);
    pthread_detach(pthread_self());

    int sock_blanc, sock_noir;
    if (rand() % 2 == 0) {
        sock_blanc = sock_j1;
        sock_noir = sock_j2;
    } else {
        sock_blanc = sock_j2;
        sock_noir = sock_j1;
    }

    char msg_b[64], msg_n[64];
    snprintf(msg_b, sizeof(msg_b), "MATCH_FOUND BLANC %s\n", pseudos_actifs[sock_noir]);
    snprintf(msg_n, sizeof(msg_n), "MATCH_FOUND NOIR %s\n", pseudos_actifs[sock_blanc]);

    send(sock_blanc, msg_b, strlen(msg_b), 0);
    send(sock_noir, msg_n, strlen(msg_n), 0);

    int gagnant = jouer_partie(sock_blanc, sock_noir);

    if (gagnant == sock_blanc) maj_stats(pseudos_actifs[sock_blanc], pseudos_actifs[sock_noir]);
    else if (gagnant == sock_noir) maj_stats(pseudos_actifs[sock_noir], pseudos_actifs[sock_blanc]);

    printf("[Partie classique] Fin. Retour des joueurs au menu.\n");
    ArgsWorker *aw1 = malloc(sizeof(ArgsWorker));
    aw1->client_sock = sock_j1;
    ArgsWorker *aw2 = malloc(sizeof(ArgsWorker));
    aw2->client_sock = sock_j2;
    pthread_t t1, t2;
    pthread_create(&t1, NULL, workers, aw1);
    pthread_create(&t2, NULL, workers, aw2);

    return NULL;
}

void lancer_tour(int id_t) {
    pthread_mutex_lock(&liste_tournois[id_t].mutex);
    int nb = liste_tournois[id_t].nb_gagnants;
    int joueurs[MAX_JOUEURS_TOURNOI];
    for (int i = 0; i < nb; i++) joueurs[i] = liste_tournois[id_t].gagnants[i];
    liste_tournois[id_t].nb_gagnants = 0;
    liste_tournois[id_t].nb_matchs_en_cours = nb / 2;
    liste_tournois[id_t].joueurs_au_tour_actuel = nb;
    pthread_mutex_unlock(&liste_tournois[id_t].mutex);

    printf("[Tournoi %d] Tour : %d joueurs, %d matchs.\n", id_t, nb, nb / 2);

    for (int i = 0; i < nb; i += 2) {
        ArgsPartie *a = malloc(sizeof(ArgsPartie));
        a->sock_j1 = joueurs[i];
        a->sock_j2 = joueurs[i + 1];
        a->id_tournoi = id_t;
        pthread_t t;
        if (pthread_create(&t, NULL, thread_partie_tournoi, a) != 0) {
            perror("pthread_create tournoi");
            free(a);
        }
    }
}

void* workers(void* arg) {
    ArgsWorker *aw = (ArgsWorker*)arg;
    int client_sock = aw->client_sock;
    free(aw);
    pthread_detach(pthread_self());

    char buffer[128];
    bool est_logge = (client_sock < MAX_FD && pseudos_actifs[client_sock][0] != '\0');
    while (1) {
        int bytes_received = recv(client_sock, buffer, sizeof(buffer) - 1, 0);
        if (bytes_received <= 0) break;
        buffer[bytes_received] = '\0';
        printf("[Worker %d] Recu : %s", client_sock, buffer);

        if (strncmp(buffer, "LOGIN ", 6) == 0) {
            char l[32], p[32];
            if (sscanf(buffer, "LOGIN %31s %31s", l, p) == 2) {
                if (gerer_login(l, p)) {
                    if (client_sock < MAX_FD) {
                        snprintf(pseudos_actifs[client_sock], sizeof(pseudos_actifs[client_sock]), "%s", l);
                    }
                    est_logge = true;
                    send(client_sock, "LOGIN_OK\n", 9, 0);
                } else {
                    send(client_sock, "LOGIN_FAIL\n", 11, 0);
                }
            }
            continue;
        }

        if (!est_logge) continue;

        if (strncmp(buffer, "CREATE_TOURNAMENT", 17) == 0) {
            char nom_t[32];
            int max_j;
            if (sscanf(buffer, "CREATE_TOURNAMENT %31s %d", nom_t, &max_j) == 2 &&
                max_j >= 2 && max_j <= MAX_JOUEURS_TOURNOI) {
                pthread_mutex_lock(&mutex_tournois);
                int id = -1;
                for (int i = 0; i < MAX_TOURNOIS; i++) {
                    if (liste_tournois[i].actif == 0) {
                        id = i;
                        break;
                    }
                }
                if (id != -1) {
                    liste_tournois[id].actif = 1;
                    snprintf(liste_tournois[id].nom, sizeof(liste_tournois[id].nom), "%s", nom_t);
                    liste_tournois[id].max_joueurs = max_j;
                    liste_tournois[id].nb_inscrits = 1;
                    liste_tournois[id].nb_gagnants = 0;
                    liste_tournois[id].nb_matchs_en_cours = 0;
                    pthread_mutex_init(&liste_tournois[id].mutex, NULL);
                    sem_init(&liste_tournois[id].sem_depart, 0, 0);
                    liste_tournois[id].sockets_joueurs[0] = client_sock;
                    printf("[Serveur] Tournoi '%s' cree id=%d max=%d\n", nom_t, id, max_j);

                    pthread_mutex_unlock(&mutex_tournois);
                    sem_wait(&liste_tournois[id].sem_depart);
                    return NULL;
                } else {
                    pthread_mutex_unlock(&mutex_tournois);
                }
            }
            continue;
        }

        if (strncmp(buffer, "GET_STATS", 9) == 0) {
            pthread_mutex_lock(&mutex_comptes);
            Compte tri[MAX_COMPTES];
            int nb = nb_comptes;
            for (int i = 0; i < nb; i++) tri[i] = comptes[i];
            for (int i = 0; i < nb - 1; i++) {
                for (int j = i + 1; j < nb; j++) {
                    if (tri[j].wins > tri[i].wins) {
                        Compte tmp = tri[i];
                        tri[i] = tri[j];
                        tri[j] = tmp;
                    }
                }
            }
            char reponse[1024] = "";
            size_t offset = 0;
            for (int i = 0; i < nb && offset < sizeof(reponse) - 1; i++) {
                int written = snprintf(reponse + offset, sizeof(reponse) - offset,
                                       "STATS_LINE %s %d %d\n", tri[i].login, tri[i].wins, tri[i].losses);
                if (written < 0 || (size_t)written >= sizeof(reponse) - offset) break;
                offset += (size_t)written;
            }
            pthread_mutex_unlock(&mutex_comptes);
            if (offset == 0) snprintf(reponse, sizeof(reponse), "STATS_LINE - 0 0\n");
            send(client_sock, reponse, strlen(reponse), 0);
            continue;
        }

        if (strncmp(buffer, "GET_TOURNAMENTS", 15) == 0) {
            char reponse[512];
            size_t offset = (size_t)snprintf(reponse, sizeof(reponse), "TOURNAMENT_LIST ");
            int count = 0;
            pthread_mutex_lock(&mutex_tournois);
            for (int i = 0; i < MAX_TOURNOIS && offset < sizeof(reponse) - 8; i++) {
                if (liste_tournois[i].actif == 1) {
                    int written = snprintf(reponse + offset, sizeof(reponse) - offset - 2,
                                           "%d:%s:%d:%d|", i, liste_tournois[i].nom,
                                           liste_tournois[i].nb_inscrits,
                                           liste_tournois[i].max_joueurs);
                    if (written < 0 || (size_t)written >= sizeof(reponse) - offset - 2) break;
                    offset += (size_t)written;
                    count++;
                }
            }
            pthread_mutex_unlock(&mutex_tournois);
            if (count == 0) {
                snprintf(reponse + offset, sizeof(reponse) - offset, "EMPTY\n");
            } else {
                snprintf(reponse + offset, sizeof(reponse) - offset, "\n");
            }
            send(client_sock, reponse, strlen(reponse), 0);
            continue;
        }

        if (strncmp(buffer, "GET_MATCHES", 11) == 0) {
            char reponse[1024];
            size_t offset = (size_t)snprintf(reponse, sizeof(reponse), "MATCH_LIST ");
            int count = 0;
            pthread_mutex_lock(&mutex_parties);
            for (int i = 0; i < MAX_PARTIES && offset < sizeof(reponse) - 8; i++) {
                if (liste_parties[i].actif == 1) {
                    int written = snprintf(reponse + offset, sizeof(reponse) - offset - 2,
                                           "%d:%s:%s|", i, liste_parties[i].joueur_blanc,
                                           liste_parties[i].joueur_noir);
                    if (written < 0 || (size_t)written >= sizeof(reponse) - offset - 2) break;
                    offset += (size_t)written;
                    count++;
                }
            }
            pthread_mutex_unlock(&mutex_parties);
            if (count == 0) {
                snprintf(reponse + offset, sizeof(reponse) - offset, "EMPTY\n");
            } else {
                snprintf(reponse + offset, sizeof(reponse) - offset, "\n");
            }
            send(client_sock, reponse, strlen(reponse), 0);
            continue;
        }

        if (strncmp(buffer, "JOIN_TOURNAMENT", 15) == 0) {
            int id_t;
            if (sscanf(buffer, "JOIN_TOURNAMENT %d", &id_t) == 1) {
                pthread_mutex_lock(&mutex_tournois);

                if (id_t >= 0 && id_t < MAX_TOURNOIS &&
                    liste_tournois[id_t].actif == 1 &&
                    liste_tournois[id_t].nb_inscrits < liste_tournois[id_t].max_joueurs) {

                    int idx = liste_tournois[id_t].nb_inscrits;
                    liste_tournois[id_t].sockets_joueurs[idx] = client_sock;
                    liste_tournois[id_t].nb_inscrits++;

                    printf("[Serveur] Joueur %d rejoint tournoi %d (%d/%d)\n",
                           client_sock, id_t,
                           liste_tournois[id_t].nb_inscrits,
                           liste_tournois[id_t].max_joueurs);

                    if (liste_tournois[id_t].nb_inscrits == liste_tournois[id_t].max_joueurs) {
                        liste_tournois[id_t].actif = 2;
                        for (int i = 0; i < liste_tournois[id_t].max_joueurs; i++) {
                            liste_tournois[id_t].gagnants[i] = liste_tournois[id_t].sockets_joueurs[i];
                        }
                        liste_tournois[id_t].nb_gagnants = liste_tournois[id_t].max_joueurs;

                        for (int i = 0; i < liste_tournois[id_t].max_joueurs - 1; i++) {
                            sem_post(&liste_tournois[id_t].sem_depart);
                        }

                        pthread_mutex_unlock(&mutex_tournois);
                        lancer_tour(id_t);
                        return NULL;
                    } else {
                        pthread_mutex_unlock(&mutex_tournois);
                        sem_wait(&liste_tournois[id_t].sem_depart);
                        return NULL;
                    }
                } else {
                    pthread_mutex_unlock(&mutex_tournois);
                }
            }
            continue;
        }

        if (strncmp(buffer, "SEARCH", 6) == 0) {
            pthread_mutex_lock(&mutex_matchmaking);
            if (joueur_en_attente == -1) {
                joueur_en_attente = client_sock;
                pthread_mutex_unlock(&mutex_matchmaking);
                return NULL;
            } else {
                int adversaire = joueur_en_attente;
                joueur_en_attente = -1;
                pthread_mutex_unlock(&mutex_matchmaking);

                printf("[Matchmaking] %d vs %d\n", adversaire, client_sock);
                ArgsPartie *a = malloc(sizeof(ArgsPartie));
                a->sock_j1 = client_sock;
                a->sock_j2 = adversaire;
                a->id_tournoi = -1;
                pthread_t t;
                if (pthread_create(&t, NULL, thread_partie_classique, a) != 0) {
                    perror("pthread_create classique");
                    free(a);
                }
                return NULL;
            }
        }
    }

    printf("[Worker %d] Deconnexion.\n", client_sock);
    pthread_mutex_lock(&mutex_matchmaking);
    if (joueur_en_attente == client_sock) joueur_en_attente = -1;
    pthread_mutex_unlock(&mutex_matchmaking);
    if (client_sock < MAX_FD) pseudos_actifs[client_sock][0] = '\0';
    close(client_sock);
    return NULL;
}

int main(void) {
    charger_comptes();
    srand((unsigned int)time(NULL));

    int server_sock = socket(PF_INET, SOCK_STREAM, 0);
    if (server_sock < 0) {
        perror("socket TCP");
        return 1;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(TCP_PORT);
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    int opt = 1;
    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    if (bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind TCP");
        close(server_sock);
        return 1;
    }
    listen(server_sock, JOUEURS_SIMULTANES);
    printf("[Serveur] TCP en ecoute sur le port %d...\n", TCP_PORT);

    server_sock_udp = socket(PF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in udp_addr;
    memset(&udp_addr, 0, sizeof(udp_addr));
    udp_addr.sin_family = AF_INET;
    udp_addr.sin_port = htons(UDP_PORT);
    udp_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server_sock_udp, (struct sockaddr*)&udp_addr, sizeof(udp_addr)) < 0) {
        perror("bind UDP");
    } else {
        printf("[Serveur] UDP spectateurs en ecoute sur le port %d...\n", UDP_PORT);
        pthread_t t_udp;
        pthread_create(&t_udp, NULL, thread_udp_ecoute, NULL);
    }

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t taille_client = sizeof(client_addr);
        int client_sock = accept(server_sock, (struct sockaddr*)&client_addr, &taille_client);
        if (client_sock < 0) {
            perror("accept");
            continue;
        }

        printf("[Serveur] Nouveau client socket %d\n", client_sock);

        ArgsWorker *aw = malloc(sizeof(ArgsWorker));
        if (!aw) {
            close(client_sock);
            continue;
        }
        aw->client_sock = client_sock;

        pthread_t t;
        if (pthread_create(&t, NULL, workers, aw) != 0) {
            perror("pthread_create worker");
            free(aw);
            close(client_sock);
        }
    }

    close(server_sock);
    return 0;
}
