UNAME_S := $(shell uname -s)

CC = gcc
CFLAGS = -Wall -Wextra -g -DASSETS_FOLDER="\"chess-engine-c/src/assets/\""

SRC_SERVER = serveur/main_serveur.c
SRC_CLIENT = client/main_client.c client/menu.c client/chat.c client/spectateurs.c
SRC_CHESS = chess-engine-c/src/chess.c chess-engine-c/src/util.c chess-engine-c/src/ds.c

EXEC_SERVER = serveur/serveur
EXEC_CLIENT = client/client

ifeq ($(UNAME_S),Linux)
    ifneq ($(wildcard $(HOME)/raylib/src/raylib.h),)
        INCLUDES = -I$(HOME)/raylib/src
        RAYLIB_LDFLAGS = -L$(HOME)/raylib/src
    endif
    LIBS_SERVER = -lpthread -lcrypto
    LIBS_CLIENT = $(RAYLIB_LDFLAGS) -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
endif

ifeq ($(UNAME_S),Darwin)
    INCLUDES = -I/opt/homebrew/include -I/opt/homebrew/opt/openssl/include
    MAC_LIB_PATHS = -L/opt/homebrew/lib -L/opt/homebrew/opt/openssl/lib
    LIBS_SERVER = $(MAC_LIB_PATHS) -lpthread -lcrypto
    LIBS_CLIENT = $(MAC_LIB_PATHS) -lraylib -framework OpenGL -framework Cocoa -framework IOKit -framework CoreVideo
endif

CFLAGS += $(INCLUDES)

all: $(EXEC_SERVER) $(EXEC_CLIENT)

$(EXEC_SERVER): $(SRC_SERVER)
	$(CC) $(CFLAGS) $(SRC_SERVER) -o $(EXEC_SERVER) $(LIBS_SERVER)

$(EXEC_CLIENT): $(SRC_CLIENT) $(SRC_CHESS)
	$(CC) $(CFLAGS) $(SRC_CLIENT) $(SRC_CHESS) -o $(EXEC_CLIENT) $(LIBS_CLIENT)

clean:
	rm -f $(EXEC_SERVER) $(EXEC_CLIENT)

re: clean all

.PHONY: all clean re
