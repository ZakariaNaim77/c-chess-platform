# Client-Server Chess Platform (C)

Multiplayer chess server and graphical client written in C for a 3rd-year systems and networking project at Polytech Montpellier.

The server handles concurrent players, classic matchmaking, knockout tournaments, live spectator broadcasts, in-game chat, and basic account management. The client uses Raylib for the interface and relies on `chess-engine-c` (included as a git submodule) for board state and move validation.

## Features

- Multi-threaded TCP server on port 8081 using POSIX threads, mutexes, and semaphores
- Account registration and login backed by OpenSSL SHA-256 with a random per-user salt and an optional `CHESS_PEPPER` environment variable
- Quick matchmaking and elimination tournaments for 4, 8, or 16 players with automatic round progression and leaderboard stats
- Live game spectator mode over UDP on port 8082, including full move history replay when a spectator joins mid-game
- In-game chat relayed between opponents and broadcast to active spectators (press `F1` to toggle the chat panel)

## Layout

    .
    ├── serveur/          Multi-threaded TCP/UDP server
    ├── client/           Raylib GUI client, menus, chat, and UDP spectator view
    ├── chess-engine-c/   Git submodule providing move generation and piece assets
    └── Makefile          Build rules for Linux and macOS

## Dependencies

- `gcc` and `make`
- OpenSSL development headers (`libssl-dev` on Ubuntu/Debian, `openssl` via Homebrew on macOS)
- Raylib (installed system-wide or built under `~/raylib/src`)

## Build and run

Clone the repository with the chess engine submodule, then compile both binaries.

    git clone --recursive https://github.com/ZakariaNaim77/c-chess-platform.git
    cd c-chess-platform
    make

Start the server from the project root (optionally setting a custom pepper for password hashing).

    CHESS_PEPPER="your_secret_pepper" ./serveur/serveur

Then open two or more terminals to launch clients and connect to `127.0.0.1:8081`.

    ./client/client

User accounts and win/loss stats are stored locally in `comptes.txt` when the server runs.

## Credits

Built in a team of three students at Polytech Montpellier. Board logic and piece sprites come from the open-source [chess-engine-c](https://github.com/alexjercan/chess-engine-c) repository.
