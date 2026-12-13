#ifndef MENU_H
#define MENU_H

#include "raylib.h"
#include <stdbool.h>

typedef enum {
    ECRAN_LOGIN,
    MENU_PRINCIPAL,
    RECHERCHE_PARTIE,
    MENU_TOURNOI,
    CREER_TOURNOI,
    REJOINDRE_TOURNOI,
    ATTENTE_SALON,
    ATTENTE_TOUR_SUIVANT,
    RESULTAT_TOURNOI,
    MENU_OBSERVATION,
    ECRAN_OBSERVATION,
    HISTORIQUE,
    EN_JEU,
    QUITTER
} EtatJeu;

typedef struct {
    int id;
    char nom[32];
    int nb_inscrits;
    int max_joueurs;
} InfoTournoi;

bool DessinerBouton(Rectangle rect, const char *texte);
EtatJeu DessinerEcranLogin(char *login, char *mdp, bool *validation);
EtatJeu DessinerMenuPrincipal(void);
EtatJeu DessinerMenuTournoi(void);
EtatJeu DessinerCreerTournoi(char *nomTournoi, int *nbJoueurs, bool *creationValidee);
EtatJeu DessinerRejoindreTournoi(InfoTournoi *liste, int nb_tournois, int *tournoiChoisi);

#endif
