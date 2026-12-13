#ifndef CHAT_H
#define CHAT_H

#include <stdbool.h>

void Chat_Init(void);
void Chat_AjouterMessage(const char *expediteur, const char *message);
void Chat_GererSaisie(void);
void Chat_Dessiner(void);
bool Chat_AUnMessageAEnvoyer(char *bufferSortie);

#endif
