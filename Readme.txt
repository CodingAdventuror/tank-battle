TANK DUEL P2P
=============

Rapport.md dans le dossier ../docs :)

1. PREREQUIS
------------
- Linux/WSL
- Compilateur C11 : gcc ou cc
- make
- Entêtes de développement ncurses
- Python 3 pour make integration (pas necessaire)

Sous Ubuntu/WSL :

    sudo apt update
    sudo apt install -y build-essential libncurses-dev python3

2. COMPILATION
--------------
Depuis la racine du projet :

    make

Le binaire est créé sous le nom ./tank_battle.

3. LANCEMENT
------------

TCP - deux joueurs :

    Terminal 1 :
    ./tank_battle --proto tcp --id 0 --players 2 --game 101 --port 5000 \
                  --peer 1=127.0.0.1:5001

    Terminal 2 :
    ./tank_battle --proto tcp --id 1 --players 2 --game 101 --port 5001 \
                  --peer 0=127.0.0.1:5000

UDP - deux joueurs :

    Terminal 1 :
    ./tank_battle --proto udp --id 0 --players 2 --game 101 --port 6000 \
                  --peer 1=127.0.0.1:6001

    Terminal 2 :
    ./tank_battle --proto udp --id 1 --players 2 --game 101 --port 6001 \
                  --peer 0=127.0.0.1:6000

TCP - trois joueurs :

    ./tank_battle --proto tcp --id 0 --players 3 --game 202 --port 7000 \
                  --peer 1=127.0.0.1:7001 --peer 2=127.0.0.1:7002
    ./tank_battle --proto tcp --id 1 --players 3 --game 202 --port 7001 \
                  --peer 0=127.0.0.1:7000 --peer 2=127.0.0.1:7002
    ./tank_battle --proto tcp --id 2 --players 3 --game 202 --port 7002 \
                  --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001

TCP - quatre joueurs :

    ./tank_battle --proto tcp --id 0 --players 4 --game 202 --port 7000 \
                  --peer 1=127.0.0.1:7001 --peer 2=127.0.0.1:7002 \
                  --peer 3=127.0.0.1:7003
    ./tank_battle --proto tcp --id 1 --players 4 --game 202 --port 7001 \
                  --peer 0=127.0.0.1:7000 --peer 2=127.0.0.1:7002 \
                  --peer 3=127.0.0.1:7003
    ./tank_battle --proto tcp --id 2 --players 4 --game 202 --port 7002 \
                  --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 \
                  --peer 3=127.0.0.1:7003
    ./tank_battle --proto tcp --id 3 --players 4 --game 202 --port 7003 \
                  --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 \
                  --peer 2=127.0.0.1:7002

Spectateur TCP :

    ./tank_battle --spectator-port 5102
    ./tank_battle --spectate 127.0.0.1:5102

Remplacez 127.0.0.1 par l'adresse LAN lorsque les machines sont distinctes.
Ajoutez --plain-ui pour utiliser l'interface texte.

4. TOUCHES
----------
- W/A/S/D ou flèches : déplacer le char
- I/J/K/L : tirer vers le haut, la gauche, le bas ou la droite
- h : afficher l'aide
- q : quitter

5. TESTS ET NETTOYAGE
---------------------
    make check
    make clean
