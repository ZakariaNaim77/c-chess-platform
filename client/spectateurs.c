#include "spectateurs.h"
#include "chat.h"
#include "menu.h"
#include "../chess-engine-c/src/chess.h"
#include "../chess-engine-c/src/util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>

#define UDP_PORT 8082

static int sock_udp = -1;
static struct sockaddr_in addr_serveur;
static chess_state_t state_obs;
static ds_dynamic_array valid_moves_obs = {0};
static bool en_observation = false;
static char nom_blanc[32] = "Blanc";
static char nom_noir[32] = "Noir";

static void DrawChessBoardReadOnly(const chess_state_t *state) {
    int cell_width = SCREEN_WIDTH / CHESS_WIDTH;
    int cell_height = SCREEN_HEIGHT / CHESS_HEIGHT;

    for (unsigned int file = 0; file < CHESS_WIDTH; file++) {
        for (unsigned int rank = 0; rank < CHESS_HEIGHT; rank++) {
            int is_light = (file + rank) % 2 == 1;
            Color color = is_light ? (Color){244, 211, 178, 255} : (Color){169, 124, 109, 255};

            int px_x = file * cell_width;
            int px_y = (CHESS_HEIGHT - 1 - rank) * cell_height;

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
}

void Obs_Init(void) {
    sock_udp = socket(PF_INET, SOCK_DGRAM, 0);
    if (sock_udp < 0) {
        perror("[Obs] Erreur creation socket UDP");
        return;
    }

    // Socket UDP non-bloquante pour ne pas figer la boucle de rendu Raylib
    int flags = fcntl(sock_udp, F_GETFL, 0);
    fcntl(sock_udp, F_SETFL, flags | O_NONBLOCK);

    memset(&addr_serveur, 0, sizeof(addr_serveur));
    addr_serveur.sin_family = AF_INET;
    addr_serveur.sin_port = htons(UDP_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr_serveur.sin_addr);

    ds_dynamic_array_init_allocator(&valid_moves_obs, sizeof(move_t), NULL);
    memset(&state_obs, 0, sizeof(chess_state_t));
    chess_init_fen(&state_obs, DS_STRING_SLICE(CHESS_START));
    chess_generate_moves(&state_obs, &valid_moves_obs);

    en_observation = false;
}

void Obs_DemanderObservation(int id_partie) {
    if (sock_udp < 0) return;

    char requete[64];
    snprintf(requete, sizeof(requete), "OBSERVE %d", id_partie);

    sendto(sock_udp, requete, strlen(requete), 0,
           (struct sockaddr *)&addr_serveur, sizeof(addr_serveur));
    printf("[Obs] Demande d'observation envoyee pour la partie %d (UDP)\n", id_partie);

    memset(&state_obs, 0, sizeof(chess_state_t));
    chess_init_fen(&state_obs, DS_STRING_SLICE(CHESS_START));
    chess_generate_moves(&state_obs, &valid_moves_obs);
    Chat_Init();

    en_observation = true;
}

bool Obs_MettreAJourEtDessiner(void) {
    if (!en_observation || sock_udp < 0) return false;

    char buffer_udp[256];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    int octets = recvfrom(sock_udp, buffer_udp, sizeof(buffer_udp) - 1, 0,
                          (struct sockaddr*)&from_addr, &from_len);
    if (octets > 0) {
        buffer_udp[octets] = '\0';

        if (strncmp(buffer_udp, "MOVE", 4) == 0) {
            int sf, sr, ef, er;
            if (sscanf(buffer_udp, "MOVE %d %d %d %d", &sf, &sr, &ef, &er) == 4) {
                int move_index = -1;
                for (unsigned int i = 0; i < valid_moves_obs.count; i++) {
                    move_t *m = NULL;
                    ds_dynamic_array_get_ref(&valid_moves_obs, i, (void **)&m);
                    if (m->start.file == sf && m->start.rank == sr &&
                        m->end.file == ef && m->end.rank == er) {
                        move_index = (int)i;
                        break;
                    }
                }

                if (move_index != -1) {
                    move_t *move = NULL;
                    ds_dynamic_array_get_ref(&valid_moves_obs, move_index, (void **)&move);
                    chess_apply_move(&state_obs, *move);
                    state_obs.current_player = chess_flip_player(state_obs.current_player);
                    chess_generate_moves(&state_obs, &valid_moves_obs);
                }
            }
        } else if (strncmp(buffer_udp, "CHAT ", 5) == 0) {
            Chat_AjouterMessage("", buffer_udp + 5);
        } else if (strncmp(buffer_udp, "PLAYERS ", 8) == 0) {
            sscanf(buffer_udp, "PLAYERS %31s %31s", nom_blanc, nom_noir);
        } else if (strncmp(buffer_udp, "END_GAME", 8) == 0) {
            printf("[Obs] La partie observee est terminee.\n");
            en_observation = false;
            return true;
        }
    }

    Chat_GererSaisie();
    DrawChessBoardReadOnly(&state_obs);
    Chat_Dessiner();

    DrawRectangle(10, 60, 350, 30, Fade(BLACK, 0.7f));
    char info_joueurs[80];
    snprintf(info_joueurs, sizeof(info_joueurs), "SPECTATEUR  |  Blanc: %s  vs  Noir: %s",
             nom_blanc, nom_noir);
    DrawText(info_joueurs, 15, 65, 15, RAYWHITE);

    if (DessinerBouton((Rectangle){10, 10, 100, 40}, "Quitter Obs")) {
        en_observation = false;
        return true;
    }

    return false;
}

void Obs_Fermer(void) {
    if (sock_udp >= 0) {
        close(sock_udp);
        sock_udp = -1;
    }
    ds_dynamic_array_free(&valid_moves_obs);
}
