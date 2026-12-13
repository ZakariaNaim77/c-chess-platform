#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include "raylib.h"
#include "menu.h"
#include "chat.h"
#include "spectateurs.h"

#include "../chess-engine-c/src/chess.h"
#include "../chess-engine-c/src/util.h"
#include "../chess-engine-c/src/ds.h"

#define TCP_PORT 8081

extern DS_ALLOCATOR allocator;

char my_color = CHESS_WHITE;
square_t selected_square = { .file = -1, .rank = -1 };
ds_dynamic_array valid_moves = {0};

char nom_tournoi[32] = "";
int nb_joueurs_tournoi = 4;
bool creation_tournoi_validee = false;

InfoTournoi tournois_dispos[10];
int nb_tournois_dispos = 0;
bool demande_liste_envoyee = false;
int id_tournoi_choisi = -1;

typedef struct {
    int id;
    char joueur_blanc[32];
    char joueur_noir[32];
} InfoPartie;

InfoPartie parties_en_cours[20];
int nb_parties_en_cours = 0;
bool demande_parties_envoyee = false;
char message_fin_tournoi[128] = "";

char my_login[32] = "";
char my_password[32] = "";
bool login_attente = false;
bool login_envoye = false;
char opponent_login[32] = "Adversaire";
bool adv_abandonne = false;

typedef struct {
    char login[32];
    int wins;
    int losses;
} StatJoueur;

StatJoueur classement[100];
int nb_classement = 0;
bool classement_demande = false;

static void reset_board(chess_state_t *state) {
    memset(state, 0, sizeof(chess_state_t));
    chess_init_fen(state, DS_STRING_SLICE(CHESS_START));
    chess_generate_moves(state, &valid_moves);
    selected_square = MK_SQUARE(-1, -1);
}

static void DrawChessBoard(const chess_state_t *state) {
    int cell_width = SCREEN_WIDTH / CHESS_WIDTH;
    int cell_height = SCREEN_HEIGHT / CHESS_HEIGHT;

    for (unsigned int file = 0; file < CHESS_WIDTH; file++) {
        for (unsigned int rank = 0; rank < CHESS_HEIGHT; rank++) {
            int is_light = (file + rank) % 2 == 1;
            Color color = is_light ? (Color){244, 211, 178, 255} : (Color){169, 124, 109, 255};

            if (selected_square.file == (int)file && selected_square.rank == (int)rank) {
                color = (Color){130, 151, 105, 255};
            }

            int draw_file = (my_color == CHESS_WHITE) ? (int)file : (int)(CHESS_WIDTH - 1 - file);
            int draw_rank = (my_color == CHESS_WHITE) ? (int)rank : (int)(CHESS_HEIGHT - 1 - rank);

            int px_x = draw_file * cell_width;
            int px_y = (CHESS_HEIGHT - 1 - draw_rank) * cell_height;

            DrawRectangle(px_x, px_y, cell_width, cell_height, color);

            square_t sq = MK_SQUARE(rank, file);
            char piece = chess_square_get(&state->board, sq);
            if (piece != CHESS_NONE) {
                Texture2D tex = LoadTextureCachedPiece(piece);
                float scale = (float)cell_width / tex.width;
                DrawTextureEx(tex, (Vector2){px_x, px_y}, 0, scale, WHITE);
            }
        }
    }

    if (selected_square.file != -1) {
        for (unsigned int i = 0; i < valid_moves.count; i++) {
            move_t *move = NULL;
            ds_dynamic_array_get_ref(&valid_moves, i, (void **)&move);

            if (move->start.file == selected_square.file && move->start.rank == selected_square.rank) {
                int draw_file = (my_color == CHESS_WHITE) ? move->end.file : (int)(CHESS_WIDTH - 1 - move->end.file);
                int draw_rank = (my_color == CHESS_WHITE) ? move->end.rank : (int)(CHESS_HEIGHT - 1 - move->end.rank);

                int cx = draw_file * cell_width + cell_width / 2;
                int cy = (CHESS_HEIGHT - 1 - draw_rank) * cell_height + cell_height / 2;
                DrawCircle(cx, cy, cell_width / 6.0f, (Color){0, 0, 0, 60});
            }
        }
    }
}

int main(void) {
    int sock = socket(PF_INET, SOCK_STREAM, 0);

    #ifdef __APPLE__
    int set = 1;
    setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, (void *)&set, sizeof(int));
    #endif

    struct sockaddr_in adresse;
    memset(&adresse, 0, sizeof(adresse));
    adresse.sin_family = AF_INET;
    adresse.sin_port = htons(TCP_PORT);
    inet_pton(AF_INET, "127.0.0.1", &adresse.sin_addr);

    printf("[Reseau] Tentative de connexion au serveur 127.0.0.1:%d...\n", TCP_PORT);
    int connected = 0;
    if (connect(sock, (struct sockaddr *)&adresse, sizeof(adresse)) == 0) {
        printf("[Reseau] Connecte !\n");
        connected = 1;
        int flags = fcntl(sock, F_GETFL, 0);
        fcntl(sock, F_SETFL, flags | O_NONBLOCK);
    } else {
        printf("[Attention] Serveur introuvable. Le jeu s'ouvre quand meme en mode local.\n");
    }

    InitWindow(SCREEN_WIDTH, SCREEN_HEIGHT, "Polytech Chess Tournament");
    SetTargetFPS(60);
    util_init(NULL, 0);

    chess_state_t state;
    ds_dynamic_array_init_allocator(&valid_moves, sizeof(move_t), &allocator);
    reset_board(&state);

    Chat_Init();
    Obs_Init();

    EtatJeu etatCourant = ECRAN_LOGIN;
    bool demande_envoyee = false;

    while (!WindowShouldClose() && etatCourant != QUITTER) {

        if (connected) {
            char buffer_reseau[1024];
            int octets = recv(sock, buffer_reseau, sizeof(buffer_reseau) - 1, 0);

            if (octets > 0) {
                buffer_reseau[octets] = '\0';

                char *debut_ligne = buffer_reseau;
                char *fin_ligne;

                while ((fin_ligne = strchr(debut_ligne, '\n')) != NULL || *debut_ligne != '\0') {
                    if (fin_ligne != NULL) {
                        *fin_ligne = '\0';
                    }

                    char *ligne = debut_ligne;

                    if (strncmp(ligne, "LOGIN_OK", 8) == 0) {
                        etatCourant = MENU_PRINCIPAL;
                        login_attente = false;
                        login_envoye = false;
                    } else if (strncmp(ligne, "LOGIN_FAIL", 10) == 0) {
                        login_attente = false;
                        login_envoye = false;
                        my_password[0] = '\0';
                    } else if (strncmp(ligne, "MATCH_FOUND BLANC", 17) == 0) {
                        sscanf(ligne, "MATCH_FOUND BLANC %31s", opponent_login);
                        printf("[Reseau] Adversaire trouve ! Tu joues les BLANCS contre %s.\n", opponent_login);
                        etatCourant = EN_JEU;
                        my_color = CHESS_WHITE;
                    } else if (strncmp(ligne, "MATCH_FOUND NOIR", 16) == 0) {
                        sscanf(ligne, "MATCH_FOUND NOIR %31s", opponent_login);
                        printf("[Reseau] Adversaire trouve ! Tu joues les NOIRS contre %s.\n", opponent_login);
                        etatCourant = EN_JEU;
                        my_color = CHESS_BLACK;
                    } else if (strncmp(ligne, "MATCH_LIST", 10) == 0) {
                        nb_parties_en_cours = 0;
                        if (strstr(ligne, "EMPTY") == NULL && strlen(ligne) > 11) {
                            char ligne_copie[1024];
                            snprintf(ligne_copie, sizeof(ligne_copie), "%s", ligne + 11);
                            char *token = strtok(ligne_copie, "|");
                            while (token != NULL && nb_parties_en_cours < 20) {
                                if (sscanf(token, "%d:%31[^:]:%31s",
                                           &parties_en_cours[nb_parties_en_cours].id,
                                           parties_en_cours[nb_parties_en_cours].joueur_blanc,
                                           parties_en_cours[nb_parties_en_cours].joueur_noir) == 3) {
                                    nb_parties_en_cours++;
                                }
                                token = strtok(NULL, "|");
                            }
                        }
                    } else if (strncmp(ligne, "TOURNAMENT_LIST", 15) == 0) {
                        nb_tournois_dispos = 0;
                        if (strstr(ligne, "EMPTY") == NULL && strlen(ligne) > 16) {
                            char ligne_copie[512];
                            snprintf(ligne_copie, sizeof(ligne_copie), "%s", ligne + 16);
                            char *token = strtok(ligne_copie, "|");
                            while (token != NULL && nb_tournois_dispos < 10) {
                                if (sscanf(token, "%d:%31[^:]:%d:%d",
                                           &tournois_dispos[nb_tournois_dispos].id,
                                           tournois_dispos[nb_tournois_dispos].nom,
                                           &tournois_dispos[nb_tournois_dispos].nb_inscrits,
                                           &tournois_dispos[nb_tournois_dispos].max_joueurs) == 4) {
                                    nb_tournois_dispos++;
                                }
                                token = strtok(NULL, "|");
                            }
                        }
                    } else if (strncmp(ligne, "MOVE", 4) == 0) {
                        int sf, sr, ef, er;
                        if (sscanf(ligne, "MOVE %d %d %d %d", &sf, &sr, &ef, &er) == 4) {
                            int move_index = -1;
                            for (unsigned int i = 0; i < valid_moves.count; i++) {
                                move_t *m = NULL;
                                ds_dynamic_array_get_ref(&valid_moves, i, (void **)&m);
                                if (m->start.file == sf && m->start.rank == sr &&
                                    m->end.file == ef && m->end.rank == er) {
                                    move_index = (int)i;
                                    break;
                                }
                            }

                            if (move_index != -1) {
                                move_t *move = NULL;
                                ds_dynamic_array_get_ref(&valid_moves, move_index, (void **)&move);
                                chess_apply_move(&state, *move);

                                state.current_player = chess_flip_player(state.current_player);
                                chess_generate_moves(&state, &valid_moves);
                                printf("[Moteur] Coup adverse applique.\n");

                                if (valid_moves.count == 0) {
                                    if (chess_is_checkmate(&state, state.current_player)) {
                                        if (state.current_player == my_color) {
                                            send(sock, "LOSE\n", 5, 0);
                                            printf("[Jeu] Echec et mat ! Tu as perdu.\n");
                                            reset_board(&state);
                                            demande_envoyee = false;
                                            etatCourant = MENU_PRINCIPAL;
                                        }
                                    } else {
                                        send(sock, "LOSE\n", 5, 0);
                                        printf("[Jeu] Pat ! Match nul.\n");
                                        reset_board(&state);
                                        demande_envoyee = false;
                                        etatCourant = MENU_PRINCIPAL;
                                    }
                                }
                            }
                        }
                    } else if (strncmp(ligne, "CHAT ", 5) == 0) {
                        Chat_AjouterMessage(opponent_login, ligne + 5);
                    } else if (strncmp(ligne, "STATS_LINE", 10) == 0) {
                        if (nb_classement < 100 &&
                            sscanf(ligne, "STATS_LINE %31s %d %d",
                                   classement[nb_classement].login,
                                   &classement[nb_classement].wins,
                                   &classement[nb_classement].losses) == 3) {
                            nb_classement++;
                        }
                    } else if (strncmp(ligne, "OPPONENT_RESIGNED", 17) == 0) {
                        adv_abandonne = true;
                    } else if (strncmp(ligne, "LOSE", 4) == 0) {
                        reset_board(&state);
                        demande_envoyee = false;
                        if (etatCourant == EN_JEU) etatCourant = MENU_PRINCIPAL;
                    } else if (strncmp(ligne, "TOURNAMENT_WAIT", 15) == 0) {
                        printf("[Tournoi] En attente du prochain tour...\n");
                        reset_board(&state);
                        etatCourant = ATTENTE_TOUR_SUIVANT;
                    } else if (strncmp(ligne, "TOURNAMENT_ELIMINATED", 21) == 0) {
                        printf("[Tournoi] Elimine.\n");
                        reset_board(&state);
                        demande_envoyee = false;
                        snprintf(message_fin_tournoi, sizeof(message_fin_tournoi),
                                 "VOUS AVEZ ETE ELIMINE DU TOURNOI.");
                        etatCourant = RESULTAT_TOURNOI;
                    } else if (strncmp(ligne, "TOURNAMENT_WINNER", 17) == 0) {
                        printf("[Tournoi] Gagnant absolu !\n");
                        reset_board(&state);
                        demande_envoyee = false;
                        snprintf(message_fin_tournoi, sizeof(message_fin_tournoi),
                                 "CHAMPION ! VOUS AVEZ REMPORTE LE TOURNOI !");
                        etatCourant = RESULTAT_TOURNOI;
                    } else if (strncmp(ligne, "TOURNAMENT_RANK", 15) == 0) {
                        int rank = 0;
                        sscanf(ligne, "TOURNAMENT_RANK %d", &rank);

                        printf("[Tournoi] Elimine, tu finis rang : %d.\n", rank);
                        reset_board(&state);
                        demande_envoyee = false;

                        if (rank == 2) {
                            snprintf(message_fin_tournoi, sizeof(message_fin_tournoi),
                                     "MEDAILLE D'ARGENT ! TU FINIS 2EME.");
                        } else if (rank == 3) {
                            snprintf(message_fin_tournoi, sizeof(message_fin_tournoi),
                                     "MEDAILLE DE BRONZE ! TU FINIS 3/4EME.");
                        } else if (rank == 5) {
                            snprintf(message_fin_tournoi, sizeof(message_fin_tournoi),
                                     "TOP 8 ! TU ATTEINS LES QUARTS DE FINALE.");
                        } else {
                            snprintf(message_fin_tournoi, sizeof(message_fin_tournoi),
                                     "VOUS AVEZ ETE ELIMINE DU TOURNOI.");
                        }

                        etatCourant = RESULTAT_TOURNOI;
                    }

                    if (fin_ligne != NULL) {
                        debut_ligne = fin_ligne + 1;
                    } else {
                        break;
                    }
                }
            }
        }

        if (etatCourant == EN_JEU) {
            Chat_GererSaisie();
            char msg_a_envoyer[128];
            if (Chat_AUnMessageAEnvoyer(msg_a_envoyer)) {
                if (connected) {
                    char buffer[256];
                    snprintf(buffer, sizeof(buffer), "CHAT %s\n", msg_a_envoyer);
                    send(sock, buffer, strlen(buffer), 0);
                }
                Chat_AjouterMessage(my_login, msg_a_envoyer);
            }

            if (state.current_player == my_color && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                int cell_width = SCREEN_WIDTH / CHESS_WIDTH;
                int cell_height = SCREEN_HEIGHT / CHESS_HEIGHT;

                int mouse_file = GetMouseX() / cell_width;
                int mouse_rank = CHESS_HEIGHT - 1 - (GetMouseY() / cell_height);

                int file = (my_color == CHESS_WHITE) ? mouse_file : (int)(CHESS_WIDTH - 1 - mouse_file);
                int rank = (my_color == CHESS_WHITE) ? mouse_rank : (int)(CHESS_HEIGHT - 1 - mouse_rank);

                if (file >= 0 && file < (int)CHESS_WIDTH && rank >= 0 && rank < (int)CHESS_HEIGHT) {
                    square_t clicked_sq = MK_SQUARE(rank, file);
                    char piece_cliquee = chess_square_get(&state.board, clicked_sq);

                    if (selected_square.file != -1) {
                        int move_index = -1;
                        for (unsigned int i = 0; i < valid_moves.count; i++) {
                            move_t *m = NULL;
                            ds_dynamic_array_get_ref(&valid_moves, i, (void **)&m);
                            if (m->start.file == selected_square.file && m->start.rank == selected_square.rank &&
                                m->end.file == clicked_sq.file && m->end.rank == clicked_sq.rank) {
                                move_index = (int)i;
                                break;
                            }
                        }

                        if (move_index != -1) {
                            move_t *move = NULL;
                            ds_dynamic_array_get_ref(&valid_moves, move_index, (void **)&move);

                            if (connected) {
                                char buffer[64];
                                snprintf(buffer, sizeof(buffer), "MOVE %d %d %d %d\n",
                                         move->start.file, move->start.rank, move->end.file, move->end.rank);
                                send(sock, buffer, strlen(buffer), 0);
                            }

                            chess_apply_move(&state, *move);
                            state.current_player = chess_flip_player(state.current_player);
                            chess_generate_moves(&state, &valid_moves);
                            selected_square = MK_SQUARE(-1, -1);
                        } else {
                            if (piece_cliquee != CHESS_NONE && (piece_cliquee & COLOR_FLAG) == my_color) {
                                selected_square = clicked_sq;
                            } else {
                                selected_square = MK_SQUARE(-1, -1);
                            }
                        }
                    } else {
                        if (piece_cliquee != CHESS_NONE && (piece_cliquee & COLOR_FLAG) == my_color) {
                            selected_square = clicked_sq;
                        }
                    }
                }
            }
        }

        BeginDrawing();
        ClearBackground(RAYWHITE);

        switch (etatCourant) {

            case ECRAN_LOGIN:
                etatCourant = DessinerEcranLogin(my_login, my_password, &login_attente);
                if (login_attente && !login_envoye && connected) {
                    char buffer[128];
                    snprintf(buffer, sizeof(buffer), "LOGIN %s %s\n", my_login, my_password);
                    send(sock, buffer, strlen(buffer), 0);
                    login_envoye = true;
                }
                break;

            case MENU_PRINCIPAL:
                etatCourant = DessinerMenuPrincipal();
                break;

            case RECHERCHE_PARTIE:
                if (!demande_envoyee && connected) {
                    const char *msg = "SEARCH\n";
                    send(sock, msg, strlen(msg), 0);
                    demande_envoyee = true;
                    printf("[Reseau] Demande de matchmaking envoyee !\n");
                }

                DrawText("Recherche d'un adversaire...", 200, 300, 30, DARKGRAY);

                if (DessinerBouton((Rectangle){300, 500, 200, 50}, "Retour")) {
                    etatCourant = MENU_PRINCIPAL;
                    demande_envoyee = false;
                }
                break;

            case MENU_TOURNOI:
                demande_liste_envoyee = false;
                etatCourant = DessinerMenuTournoi();
                break;

            case CREER_TOURNOI:
                etatCourant = DessinerCreerTournoi(nom_tournoi, &nb_joueurs_tournoi, &creation_tournoi_validee);
                if (creation_tournoi_validee && connected) {
                    char buffer[128];
                    snprintf(buffer, sizeof(buffer), "CREATE_TOURNAMENT %s %d\n", nom_tournoi, nb_joueurs_tournoi);
                    send(sock, buffer, strlen(buffer), 0);
                    creation_tournoi_validee = false;
                    printf("[Reseau] Demande de creation du tournoi %s (%d joueurs) envoyee.\n",
                           nom_tournoi, nb_joueurs_tournoi);
                }
                break;

            case REJOINDRE_TOURNOI:
                if (!demande_liste_envoyee && connected) {
                    send(sock, "GET_TOURNAMENTS\n", 16, 0);
                    demande_liste_envoyee = true;
                }

                etatCourant = DessinerRejoindreTournoi(tournois_dispos, nb_tournois_dispos, &id_tournoi_choisi);

                if (etatCourant == ATTENTE_SALON) {
                    char buffer_join[64];
                    snprintf(buffer_join, sizeof(buffer_join), "JOIN_TOURNAMENT %d\n", id_tournoi_choisi);
                    send(sock, buffer_join, strlen(buffer_join), 0);
                    printf("[Reseau] Demande envoyee pour rejoindre le tournoi %d\n", id_tournoi_choisi);
                }
                break;

            case ATTENTE_TOUR_SUIVANT:
                DrawText("VICTOIRE !", 300, 200, 40, DARKGREEN);
                DrawText("En attente de la fin des autres matchs...", 150, 300, 25, DARKGRAY);
                DrawText("Le prochain tour (demi-finale/finale) va bientot commencer.", 100, 350, 20, GRAY);
                break;

            case RESULTAT_TOURNOI:
                DrawText("FIN DU TOURNOI", 250, 150, 40, BLACK);
                DrawText(message_fin_tournoi, 150, 300, 20,
                         strstr(message_fin_tournoi, "CHAMPION") ? DARKGREEN : MAROON);

                if (DessinerBouton((Rectangle){250, 500, 300, 50}, "Retour au Menu")) {
                    etatCourant = MENU_PRINCIPAL;
                }
                break;

            case ATTENTE_SALON:
                DrawText("En attente de joueurs pour le tournoi...", 150, 300, 30, DARKGRAY);

                if (DessinerBouton((Rectangle){300, 500, 200, 50}, "Quitter le salon")) {
                    etatCourant = MENU_TOURNOI;
                }
                break;

            case MENU_OBSERVATION:
                if (!demande_parties_envoyee && connected) {
                    send(sock, "GET_MATCHES\n", 12, 0);
                    demande_parties_envoyee = true;
                }

                DrawText("Parties en direct", 250, 50, 30, BLACK);

                if (nb_parties_en_cours == 0) {
                    DrawText("Aucune partie en cours.", 230, 200, 20, DARKGRAY);
                } else {
                    int startY = 120;
                    for (int i = 0; i < nb_parties_en_cours; i++) {
                        char btn_text[100];
                        snprintf(btn_text, sizeof(btn_text), "%s (Blancs) vs %s (Noirs)",
                                 parties_en_cours[i].joueur_blanc, parties_en_cours[i].joueur_noir);

                        if (DessinerBouton((Rectangle){150, startY, 400, 40}, btn_text)) {
                            Obs_DemanderObservation(parties_en_cours[i].id);
                            etatCourant = ECRAN_OBSERVATION;
                        }
                        startY += 50;
                    }
                }

                if (DessinerBouton((Rectangle){250, 600, 200, 50}, "Retour")) {
                    demande_parties_envoyee = false;
                    etatCourant = MENU_PRINCIPAL;
                }
                break;

            case ECRAN_OBSERVATION:
                if (Obs_MettreAJourEtDessiner()) {
                    demande_parties_envoyee = false;
                    etatCourant = MENU_PRINCIPAL;
                }
                break;

            case HISTORIQUE:
                if (!classement_demande && connected) {
                    nb_classement = 0;
                    send(sock, "GET_STATS\n", 10, 0);
                    classement_demande = true;
                }
                DrawText("CLASSEMENT DES JOUEURS", 220, 50, 30, BLACK);
                DrawText("#   Joueur          Victoires   Defaites", 80, 100, 18, DARKGRAY);
                for (int i = 0; i < nb_classement && i < 10; i++) {
                    char ligne[128];
                    snprintf(ligne, sizeof(ligne), "%d.  %-18s %d           %d",
                             i + 1, classement[i].login, classement[i].wins, classement[i].losses);
                    Color c = (strcmp(classement[i].login, my_login) == 0) ? MAROON : BLACK;
                    DrawText(ligne, 80, 130 + i * 35, 20, c);
                }
                if (DessinerBouton((Rectangle){300, 650, 200, 50}, "Retour")) {
                    etatCourant = MENU_PRINCIPAL;
                    classement_demande = false;
                }
                break;

            case EN_JEU:
                DrawChessBoard(&state);
                Chat_Dessiner();

                if (adv_abandonne) {
                    DrawRectangle(200, 300, 400, 150, RAYWHITE);
                    DrawRectangleLines(200, 300, 400, 150, DARKGRAY);
                    DrawText("L'adversaire a abandonne !", 220, 340, 20, BLACK);
                    DrawText("Tu as gagne !", 300, 370, 20, DARKGREEN);
                    if (DessinerBouton((Rectangle){280, 410, 160, 35}, "OK")) {
                        adv_abandonne = false;
                        demande_envoyee = false;
                        reset_board(&state);
                        Chat_Init();
                        etatCourant = MENU_PRINCIPAL;
                    }
                }

                if (DessinerBouton((Rectangle){10, 10, 100, 40}, "Quitter")) {
                    if (connected) {
                        send(sock, "LOSE\n", 5, 0);
                    }
                    reset_board(&state);
                    demande_envoyee = false;
                    Chat_Init();
                    etatCourant = MENU_PRINCIPAL;
                }
                break;

            case QUITTER:
                break;
        }

        EndDrawing();
    }

    ds_dynamic_array_free(&valid_moves);
    Obs_Fermer();
    if (connected) close(sock);
    CloseWindow();
    return 0;
}
