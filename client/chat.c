#include "chat.h"
#include "raylib.h"
#include <string.h>
#include <stdio.h>

#define MAX_MESSAGES 8
#define MAX_MSG_LEN 100

static char historique[MAX_MESSAGES][MAX_MSG_LEN + 20];
static int nb_messages = 0;

static char saisie[MAX_MSG_LEN + 1] = "\0";
static int lettre_count = 0;
static bool demande_envoi = false;
static bool chat_visible = true;

void Chat_Init(void) {
    nb_messages = 0;
    lettre_count = 0;
    saisie[0] = '\0';
    demande_envoi = false;
    chat_visible = true;
}

void Chat_AjouterMessage(const char *expediteur, const char *message) {
    if (nb_messages >= MAX_MESSAGES) {
        for (int i = 0; i < MAX_MESSAGES - 1; i++) {
            strcpy(historique[i], historique[i + 1]);
        }
        nb_messages = MAX_MESSAGES - 1;
    }

    snprintf(historique[nb_messages], sizeof(historique[nb_messages]), "%s: %s", expediteur, message);
    nb_messages++;
}

void Chat_GererSaisie(void) {
    // F1 affiche ou masque le panneau de chat
    if (!chat_visible) {
        if (IsKeyPressed(KEY_F1)) {
            chat_visible = true;
        }
        return;
    }

    if (lettre_count == 0 && IsKeyPressed(KEY_F1)) {
        chat_visible = false;
        return;
    }

    int key = GetCharPressed();
    while (key > 0) {
        if ((key >= 32) && (key <= 125) && (lettre_count < MAX_MSG_LEN)) {
            saisie[lettre_count] = (char)key;
            saisie[lettre_count + 1] = '\0';
            lettre_count++;
        }
        key = GetCharPressed();
    }

    if (IsKeyPressed(KEY_BACKSPACE)) {
        lettre_count--;
        if (lettre_count < 0) lettre_count = 0;
        saisie[lettre_count] = '\0';
    }

    if (IsKeyPressed(KEY_ENTER) && lettre_count > 0) {
        demande_envoi = true;
    }
}

void Chat_Dessiner(void) {
    if (!chat_visible) {
        const char* texte_indic = "F1 : afficher le chat";
        int text_width = MeasureText(texte_indic, 15);

        DrawRectangle(5, 665, text_width + 10, 25, Fade(BLACK, 0.6f));
        DrawText(texte_indic, 10, 670, 15, RAYWHITE);
        return;
    }

    int x = 400;
    int y = 400;
    int largeur = 290;
    int hauteur = 290;

    DrawRectangle(x, y, largeur, hauteur, Fade(RAYWHITE, 0.85f));
    DrawRectangleLines(x, y, largeur, hauteur, DARKGRAY);

    int msg_y = y + 10;
    for (int i = 0; i < nb_messages; i++) {
        DrawText(historique[i], x + 10, msg_y, 15, BLACK);
        msg_y += 20;
    }

    int input_y = y + hauteur - 40;
    DrawRectangle(x + 5, input_y, largeur - 10, 35, LIGHTGRAY);
    DrawRectangleLines(x + 5, input_y, largeur - 10, 35, GRAY);
    DrawText(saisie, x + 10, input_y + 10, 15, DARKBLUE);

    if (((int)(GetTime() * 2)) % 2 == 0) {
        int text_width = MeasureText(saisie, 15);
        DrawText("_", x + 10 + text_width, input_y + 10, 15, DARKBLUE);
    }
}

bool Chat_AUnMessageAEnvoyer(char *bufferSortie) {
    if (demande_envoi) {
        strcpy(bufferSortie, saisie);
        saisie[0] = '\0';
        lettre_count = 0;
        demande_envoi = false;
        return true;
    }
    return false;
}
