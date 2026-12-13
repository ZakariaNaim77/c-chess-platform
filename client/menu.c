#include "menu.h"
#include <string.h>
#include <stdio.h>

bool DessinerBouton(Rectangle rect, const char *texte) {
    bool estClique = false;
    Vector2 souris = GetMousePosition();
    bool survol = CheckCollisionPointRec(souris, rect);

    Color couleurBouton = survol ? LIGHTGRAY : RAYWHITE;
    DrawRectangleRec(rect, couleurBouton);
    DrawRectangleLinesEx(rect, 2, DARKGRAY);

    int textWidth = MeasureText(texte, 20);
    DrawText(texte, rect.x + (rect.width - textWidth) / 2, rect.y + 15, 20, DARKGRAY);

    if (survol && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        estClique = true;
    }

    return estClique;
}

EtatJeu DessinerMenuPrincipal(void) {
    DrawText("WORLD POLYTECH CHESS", 150, 100, 40, BLACK);

    int startY = 250;
    int espacement = 70;

    if (DessinerBouton((Rectangle){250, startY, 300, 50}, "Jouer une partie")) {
        return RECHERCHE_PARTIE;
    }

    if (DessinerBouton((Rectangle){250, startY + espacement, 300, 50}, "Tournois")) {
        return MENU_TOURNOI;
    }

    if (DessinerBouton((Rectangle){250, startY + espacement * 2, 300, 50}, "Observer une partie")) {
        return MENU_OBSERVATION;
    }

    if (DessinerBouton((Rectangle){250, startY + espacement * 3, 300, 50}, "Historique & Stats")) {
        return HISTORIQUE;
    }

    if (DessinerBouton((Rectangle){250, startY + espacement * 4, 300, 50}, "Quitter")) {
        return QUITTER;
    }

    return MENU_PRINCIPAL;
}

EtatJeu DessinerMenuTournoi(void) {
    DrawText("MENU DES TOURNOIS", 200, 100, 40, BLACK);

    if (DessinerBouton((Rectangle){250, 250, 300, 50}, "Creer un Tournoi")) return CREER_TOURNOI;
    if (DessinerBouton((Rectangle){250, 350, 300, 50}, "Rejoindre un Tournoi")) return REJOINDRE_TOURNOI;
    if (DessinerBouton((Rectangle){250, 450, 300, 50}, "Retour au Menu")) return MENU_PRINCIPAL;

    return MENU_TOURNOI;
}

EtatJeu DessinerCreerTournoi(char *nomTournoi, int *nbJoueurs, bool *creationValidee) {
    DrawText("CREER UN TOURNOI", 220, 80, 40, BLACK);

    DrawText("Nom du tournoi :", 150, 180, 20, DARKGRAY);
    DrawRectangle(150, 210, 400, 40, LIGHTGRAY);
    DrawText(nomTournoi, 160, 220, 20, MAROON);

    int key = GetCharPressed();
    while (key > 0) {
        if ((key >= 32) && (key <= 125) && (strlen(nomTournoi) < 30)) {
            int len = (int)strlen(nomTournoi);
            nomTournoi[len] = (char)key;
            nomTournoi[len + 1] = '\0';
        }
        key = GetCharPressed();
    }
    if (IsKeyPressed(KEY_BACKSPACE)) {
        int len = (int)strlen(nomTournoi);
        if (len > 0) nomTournoi[len - 1] = '\0';
    }

    DrawText("Nombre de joueurs :", 150, 280, 20, DARKGRAY);
    Color col4 = (*nbJoueurs == 4) ? GREEN : RAYWHITE;
    Color col8 = (*nbJoueurs == 8) ? GREEN : RAYWHITE;
    Color col16 = (*nbJoueurs == 16) ? GREEN : RAYWHITE;

    if (CheckCollisionPointRec(GetMousePosition(), (Rectangle){150, 310, 80, 40}) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) *nbJoueurs = 4;
    if (CheckCollisionPointRec(GetMousePosition(), (Rectangle){250, 310, 80, 40}) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) *nbJoueurs = 8;
    if (CheckCollisionPointRec(GetMousePosition(), (Rectangle){350, 310, 80, 40}) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) *nbJoueurs = 16;

    DrawRectangle(150, 310, 80, 40, col4); DrawText("4", 180, 320, 20, BLACK);
    DrawRectangle(250, 310, 80, 40, col8); DrawText("8", 280, 320, 20, BLACK);
    DrawRectangle(350, 310, 80, 40, col16); DrawText("16", 380, 320, 20, BLACK);

    if (strlen(nomTournoi) > 0 && *nbJoueurs > 0) {
        if (DessinerBouton((Rectangle){250, 450, 300, 50}, "VALIDER LA CREATION")) {
            *creationValidee = true;
            return ATTENTE_SALON;
        }
    }

    if (DessinerBouton((Rectangle){250, 550, 300, 50}, "Annuler")) {
        nomTournoi[0] = '\0';
        return MENU_TOURNOI;
    }

    return CREER_TOURNOI;
}

EtatJeu DessinerRejoindreTournoi(InfoTournoi *liste, int nb_tournois, int *tournoiChoisi) {
    DrawText("TOURNOIS DISPONIBLES", 180, 80, 40, BLACK);

    if (nb_tournois == 0) {
        DrawText("Aucun tournoi en cours...", 250, 200, 20, GRAY);
    } else {
        int startY = 180;
        for (int i = 0; i < nb_tournois; i++) {
            char texteBouton[100];
            snprintf(texteBouton, sizeof(texteBouton), "%s (%d/%d joueurs)",
                     liste[i].nom, liste[i].nb_inscrits, liste[i].max_joueurs);

            if (DessinerBouton((Rectangle){200, startY + (i * 60), 400, 40}, texteBouton)) {
                *tournoiChoisi = liste[i].id;
                return ATTENTE_SALON;
            }
        }
    }

    if (DessinerBouton((Rectangle){250, 550, 300, 50}, "Retour")) return MENU_TOURNOI;

    return REJOINDRE_TOURNOI;
}

EtatJeu DessinerEcranLogin(char *login, char *mdp, bool *validation) {
    DrawText("CONNEXION / INSCRIPTION", 160, 150, 30, BLACK);
    DrawText("Si le compte n'existe pas, il sera cree.", 180, 200, 20, DARKGRAY);

    static int focus = 0;

    if (CheckCollisionPointRec(GetMousePosition(), (Rectangle){250, 250, 300, 40}) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) focus = 0;
    if (CheckCollisionPointRec(GetMousePosition(), (Rectangle){250, 320, 300, 40}) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) focus = 1;

    DrawText("Login:", 150, 260, 20, BLACK);
    DrawRectangleRec((Rectangle){250, 250, 300, 40}, focus == 0 ? LIGHTGRAY : RAYWHITE);
    DrawRectangleLines(250, 250, 300, 40, DARKGRAY);
    DrawText(login, 260, 260, 20, DARKBLUE);

    DrawText("Mdp:", 170, 330, 20, BLACK);
    DrawRectangleRec((Rectangle){250, 320, 300, 40}, focus == 1 ? LIGHTGRAY : RAYWHITE);
    DrawRectangleLines(250, 320, 300, 40, DARKGRAY);

    char mdp_cache[32] = "";
    for (size_t i = 0; i < strlen(mdp) && i < sizeof(mdp_cache) - 1; i++) mdp_cache[i] = '*';
    DrawText(mdp_cache, 260, 330, 20, DARKBLUE);

    int key = GetCharPressed();
    while (key > 0) {
        if (key >= 32 && key <= 125) {
            if (focus == 0 && strlen(login) < 30) {
                int len = (int)strlen(login);
                login[len] = (char)key;
                login[len + 1] = '\0';
            } else if (focus == 1 && strlen(mdp) < 30) {
                int len = (int)strlen(mdp);
                mdp[len] = (char)key;
                mdp[len + 1] = '\0';
            }
        }
        key = GetCharPressed();
    }

    if (IsKeyPressed(KEY_BACKSPACE)) {
        if (focus == 0 && strlen(login) > 0) login[strlen(login) - 1] = '\0';
        if (focus == 1 && strlen(mdp) > 0) mdp[strlen(mdp) - 1] = '\0';
    }

    if (strlen(login) > 0 && strlen(mdp) > 0) {
        if (DessinerBouton((Rectangle){250, 400, 300, 50}, "Valider")) {
            *validation = true;
        }
    }

    return ECRAN_LOGIN;
}
