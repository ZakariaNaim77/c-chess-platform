#ifndef SPECTATEURS_H
#define SPECTATEURS_H

#include "raylib.h"
#include <stdbool.h>

void Obs_Init(void);
void Obs_DemanderObservation(int id_partie);
bool Obs_MettreAJourEtDessiner(void);
void Obs_Fermer(void);

#endif
