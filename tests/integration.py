#!/usr/bin/env python3
"""Tests d'integration locaux pour Tank Duel P2P.

Lance de vrais pairs sur la boucle locale et les pilote via stdin ; verifie que
tous annoncent le meme hash d'etat apres chaque tour. Aucun paquet tiers requis.
"""

import os
import re
import select
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "tank_battle"))
HOST = "127.0.0.1"


class Peer:
    def __init__(self, binary, args, label):
        self.label = label
        self.log = ""
        self.buf = ""
        self.proc = subprocess.Popen(
            [binary] + args,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        os.set_blocking(self.proc.stdout.fileno(), False)

    def _read_once(self, timeout):
        try:
            ready, _, _ = select.select([self.proc.stdout], [], [], timeout)
        except (OSError, ValueError):
            return False
        if not ready:
            return False
        try:
            data = os.read(self.proc.stdout.fileno(), 4096)
        except BlockingIOError:
            return False
        if not data:
            return False
        text = data.decode("utf-8", "replace")
        self.buf += text
        self.log += text
        return True

    def wait_for(self, pattern, timeout=25.0, regex=False):
        compiled = re.compile(pattern) if regex else None
        deadline = time.monotonic() + timeout
        while True:
            if regex:
                match = compiled.search(self.buf)
                if match:
                    self.buf = self.buf[match.end():]
                    return match.group(1) if match.groups() else match.group(0)
            elif pattern in self.buf:
                index = self.buf.index(pattern) + len(pattern)
                self.buf = self.buf[index:]
                return pattern

            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(
                    f"{self.label} : delai depasse en attendant {pattern!r}\n"
                    f"--- fin du journal ---\n{self.log[-2500:]}"
                )
            self._read_once(min(0.2, remaining))
            if self.proc.poll() is not None:
                while self._read_once(0):
                    pass
                if regex:
                    match = compiled.search(self.buf)
                    if match:
                        self.buf = self.buf[match.end():]
                        return match.group(1) if match.groups() else match.group(0)
                elif pattern in self.buf:
                    index = self.buf.index(pattern) + len(pattern)
                    self.buf = self.buf[index:]
                    return pattern
                raise AssertionError(
                    f"{self.label} : le processus s'est termine ({self.proc.returncode}) "
                    f"en attendant {pattern!r}\n--- fin du journal ---\n{self.log[-2500:]}"
                )

    def wait_prompt(self, player_id, timeout=25.0):
        return self.wait_for(f"P{player_id}> ", timeout=timeout)

    def wait_state(self, player_id, turn, timeout=25.0):
        pattern = rf"\[state\] P{player_id}, tour {turn}, hash ([0-9a-f]{{16}})"
        return self.wait_for(pattern, timeout=timeout, regex=True)

    def send(self, command):
        self.proc.stdin.write((command + "\n").encode("ascii"))
        self.proc.stdin.flush()

    def wait_exit(self, timeout=25.0):
        deadline = time.monotonic() + timeout
        while self.proc.poll() is None:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(
                    f"{self.label} : le processus ne s'est pas termine\n"
                    f"--- fin du journal ---\n{self.log[-2500:]}"
                )
            self._read_once(min(0.2, remaining))
        while self._read_once(0):
            pass
        return self.proc.returncode

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=2)


def peer_args(proto, peer_id, nplayers, base_port, game_id, map_name="classic",
              spectator_port=None):
    args = [
        "--proto", proto,
        "--id", str(peer_id),
        "--players", str(nplayers),
        "--game", str(game_id),
        "--map", map_name,
        "--port", str(base_port + peer_id),
        "--plain-ui",
    ]
    if spectator_port is not None:
        args += ["--spectator-port", str(spectator_port)]
    for other in range(nplayers):
        if other != peer_id:
            args += ["--peer", f"{other}={HOST}:{base_port + other}"]
    return args


def start_group(proto, nplayers, base_port, game_id, map_name="classic"):
    peers = []
    for peer_id in range(nplayers):
        label = f"{proto}-P{peer_id}"
        peer = Peer(BIN, peer_args(proto, peer_id, nplayers, base_port, game_id,
                                   map_name), label)
        peers.append(peer)

    initial = []
    for peer_id, peer in enumerate(peers):
        initial.append(peer.wait_for(r"Hash initial de l'etat : ([0-9a-f]{16})",
                                     regex=True))
    if len(set(initial)) != 1:
        raise AssertionError(f"{proto} : les hash initiaux different : {initial}")
    print(f"  hash initial (tous les pairs) : {initial[0]}")
    return peers


def run_full_two_player(proto, base_port, game_id):
    print(f"[TEST] Partie complete a 2 joueurs ({proto.upper()})")
    peers = start_group(proto, 2, base_port, game_id)
    commands = [
        "droite", "gauche", "right", "left", "right", "left",
        "down", "left", "down", "left", "tir-bas", "up", "fire-down",
    ]
    hashes = {}
    try:
        for turn, command in enumerate(commands):
            current = turn % 2
            peers[current].wait_prompt(current)
            peers[current].send(command)
            hashes[turn] = [
                peer.wait_state(peer_id, turn) for peer_id, peer in enumerate(peers)
            ]
            if len(set(hashes[turn])) != 1:
                raise AssertionError(
                    f"divergence de hash au tour {turn} : {hashes[turn]}"
                )
            print(f"  tour {turn:2d} : P{current} {command.upper():5s} "
                  f"-> {hashes[turn][0]}")

        final_hashes = []
        for peer_id, peer in enumerate(peers):
            rc = peer.wait_exit()
            if rc != 0:
                raise AssertionError(f"{peer.label} : code de sortie {rc}\n{peer.log[-2500:]}")
            match = re.search(r"Hash final de l'etat : ([0-9a-f]{16})", peer.log)
            if match is None:
                raise AssertionError(f"{peer.label} : hash final absent de la sortie")
            final_hashes.append(match.group(1))
            if "Vainqueur : P0" not in peer.log:
                raise AssertionError(f"{peer.label} : P0 devrait gagner")

        if len(set(final_hashes)) != 1:
            raise AssertionError(f"les hash finaux different : {final_hashes}")
        if final_hashes[0] != hashes[len(commands) - 1][0]:
            raise AssertionError("le hash final ne correspond pas au hash du dernier tour")
        print(f"  REUSSI : tous les pairs se sont termines correctement ; "
              f"vainqueur P0 ; hash final {final_hashes[0]}")
        return final_hashes[0]
    finally:
        for peer in peers:
            peer.stop()


def run_partial(proto, nplayers, base_port, game_id, turns, map_name):
    print(f"[TEST] Convergence a {nplayers} joueurs ({proto.upper()}, "
          f"{turns} tours, carte {map_name})")
    peers = start_group(proto, nplayers, base_port, game_id, map_name)
    try:
        last_hashes = None
        commands = ["droite", "gauche", "gauche", "droite"]
        for turn in range(turns):
            current = turn % nplayers
            # Les rangees exterieures sont libres sur toutes les cartes.
            command = commands[current]
            peers[current].wait_prompt(current)
            peers[current].send(command)
            last_hashes = [
                peer.wait_state(peer_id, turn) for peer_id, peer in enumerate(peers)
            ]
            if len(set(last_hashes)) != 1:
                raise AssertionError(
                    f"divergence de hash au tour {turn} : {last_hashes}"
                )
        print(f"  REUSSI : les {nplayers} pairs sont d'accord au tour "
              f"{turns - 1} ; hash {last_hashes[0]}")
        return last_hashes[0]
    finally:
        for peer in peers:
            peer.stop()

def run_spectator_check(base_port):
    print("[TEST] Snapshot du spectateur TCP en lecture seule")
    game_id = 404
    spectator_port = base_port + 2
    peers = []
    observer = None
    try:
        for peer_id in range(2):
            extra_port = spectator_port if peer_id == 0 else None
            peer = Peer(
                BIN,
                peer_args("tcp", peer_id, 2, base_port, game_id, "fortress",
                          extra_port),
                f"tcp-spectator-P{peer_id}",
            )
            peers.append(peer)
        hashes = [
            peer.wait_for(r"Hash initial de l'etat : ([0-9a-f]{16})", regex=True)
            for peer in peers
        ]
        if len(set(hashes)) != 1:
            raise AssertionError(f"les pairs du test spectateur ont diverge au depart : {hashes}")

        observer = socket.create_connection((HOST, spectator_port), timeout=5)
        observer.settimeout(5)
        peers[0].wait_prompt(0)
        peers[0].send("droite")
        turn_hashes = [
            peer.wait_state(peer_id, 0) for peer_id, peer in enumerate(peers)
        ]
        if len(set(turn_hashes)) != 1:
            raise AssertionError(f"les joueurs ont diverge pendant le test spectateur : {turn_hashes}")

        state_line = observer.makefile("r", encoding="ascii").readline()
        fields = state_line.split()
        if len(fields) != 37 or fields[0] != "STATE":
            raise AssertionError(f"ligne d'etat du spectateur invalide : {state_line!r}")
        if (fields[2] != "3" or fields[3] != "2" or fields[4] != "1" or
                fields[8] != turn_hashes[0]):
            raise AssertionError(f"le snapshot du spectateur est incoherent : {state_line!r}")
        print(f"  REUSSI : snapshot du tour 0 recu ; hash {fields[8]}")
    finally:
        if observer is not None:
            observer.close()
        for peer in peers:
            peer.stop()


def main():
    if not os.path.isfile(BIN):
        print(f"Binaire introuvable : {BIN}. Lancez d'abord « make ».",
              file=sys.stderr)
        return 2

    base = int(os.environ.get("TANK_TEST_PORT_BASE", "47100"))
    tcp_final = None
    udp_final = None
    try:
        tcp_final = run_full_two_player("tcp", base, 101)
        udp_final = run_full_two_player("udp", base + 10, 101)
        run_partial("tcp", 4, base + 20, 202, 9, "crossroads")
        run_partial("udp", 3, base + 30, 303, 7, "random")
        run_spectator_check(base + 40)
    finally:
        pass

    if tcp_final != udp_final:
        print(
            f"ERREUR : hash final TCP {tcp_final} different du hash UDP {udp_final}",
            file=sys.stderr,
        )
        return 1
    print(f"TCP et UDP ont produit le meme hash final pour cette partie : {tcp_final}")
    print("Tous les tests d'integration ont reussi.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
