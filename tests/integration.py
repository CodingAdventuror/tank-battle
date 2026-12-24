#!/usr/bin/env python3
"""Local integration tests for Tank Duel P2P.

Spawns real peers on loopback and drives them through stdin, checking that every
peer reports the same state hash after each turn. No third-party packages.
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
                    f"{self.label}: timed out waiting for {pattern!r}\n"
                    f"--- tail ---\n{self.log[-2500:]}"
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
                    f"{self.label}: process exited ({self.proc.returncode}) "
                    f"while waiting for {pattern!r}\n--- tail ---\n{self.log[-2500:]}"
                )

    def wait_prompt(self, player_id, timeout=25.0):
        return self.wait_for(f"P{player_id}> ", timeout=timeout)

    def wait_state(self, player_id, turn, timeout=25.0):
        pattern = rf"\[state\] P{player_id} turn {turn} hash ([0-9a-f]{{16}})"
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
                    f"{self.label}: did not exit\n--- tail ---\n{self.log[-2500:]}"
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
        initial.append(peer.wait_for(r"Initial state hash: ([0-9a-f]{16})", regex=True))
    if len(set(initial)) != 1:
        raise AssertionError(f"{proto}: initial hashes differ: {initial}")
    print(f"  initial state hash (all peers): {initial[0]}")
    return peers


def run_full_two_player(proto, base_port, game_id):
    print(f"[TEST] {proto.upper()} 2-player full game")
    peers = start_group(proto, 2, base_port, game_id)
    commands = ["m", "m", "m", "m", "m", "m", "r", "m", "m", "m", "f", "l", "f"]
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
                    f"hash divergence on turn {turn}: {hashes[turn]}"
                )
            print(f"  turn {turn:2d}: P{current} {command.upper():5s} -> {hashes[turn][0]}")

        final_hashes = []
        for peer_id, peer in enumerate(peers):
            rc = peer.wait_exit()
            if rc != 0:
                raise AssertionError(f"{peer.label}: exit code {rc}\n{peer.log[-2500:]}")
            match = re.search(r"Final state hash: ([0-9a-f]{16})", peer.log)
            if match is None:
                raise AssertionError(f"{peer.label}: no final hash in output")
            final_hashes.append(match.group(1))
            if f"Winner: P0" not in peer.log:
                raise AssertionError(f"{peer.label}: P0 should be the winner")

        if len(set(final_hashes)) != 1:
            raise AssertionError(f"final hashes differ: {final_hashes}")
        if final_hashes[0] != hashes[len(commands) - 1][0]:
            raise AssertionError("final hash does not match the turn-by-turn hash")
        print(f"  PASS: all peers exited 0; winner P0; final hash {final_hashes[0]}")
        return final_hashes[0]
    finally:
        for peer in peers:
            peer.stop()


def run_partial(proto, nplayers, base_port, game_id, turns, map_name):
    print(f"[TEST] {proto.upper()} {nplayers}-player convergence "
          f"({turns} turns, map {map_name})")
    peers = start_group(proto, nplayers, base_port, game_id, map_name)
    try:
        last_hashes = None
        for turn in range(turns):
            current = turn % nplayers
            # Rotating in place is always legal and cannot eliminate a peer,
            # so the turn order remains P0, P1, ... for the whole check.
            command = "r"
            peers[current].wait_prompt(current)
            peers[current].send(command)
            last_hashes = [
                peer.wait_state(peer_id, turn) for peer_id, peer in enumerate(peers)
            ]
            if len(set(last_hashes)) != 1:
                raise AssertionError(
                    f"hash divergence on turn {turn}: {last_hashes}"
                )
        print(f"  PASS: {nplayers} peers agreed on turn {turns - 1}; hash {last_hashes[0]}")
        return last_hashes[0]
    finally:
        for peer in peers:
            peer.stop()

def run_spectator_check(base_port):
    print("[TEST] TCP read-only spectator snapshot")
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
            peer.wait_for(r"Initial state hash: ([0-9a-f]{16})", regex=True)
            for peer in peers
        ]
        if len(set(hashes)) != 1:
            raise AssertionError(f"spectator test peers started apart: {hashes}")

        observer = socket.create_connection((HOST, spectator_port), timeout=5)
        observer.settimeout(5)
        peers[0].wait_prompt(0)
        peers[0].send("r")
        turn_hashes = [
            peer.wait_state(peer_id, 0) for peer_id, peer in enumerate(peers)
        ]
        if len(set(turn_hashes)) != 1:
            raise AssertionError(f"players diverged during spectator test: {turn_hashes}")

        state_line = observer.makefile("r", encoding="ascii").readline()
        fields = state_line.split()
        if len(fields) != 29 or fields[0] != "STATE":
            raise AssertionError(f"invalid spectator state line: {state_line!r}")
        if (fields[2] != "3" or fields[3] != "2" or fields[4] != "1" or
                fields[8] != turn_hashes[0]):
            raise AssertionError(f"spectator snapshot disagrees: {state_line!r}")
        print(f"  PASS: observer received turn 0, hash {fields[8]}")
    finally:
        if observer is not None:
            observer.close()
        for peer in peers:
            peer.stop()


def main():
    if not os.path.isfile(BIN):
        print(f"Binary not found: {BIN}. Run 'make' first.", file=sys.stderr)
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
            f"ERROR: TCP final hash {tcp_final} != UDP final hash {udp_final}",
            file=sys.stderr,
        )
        return 1
    print(f"TCP and UDP produced the same final hash for the same game: {tcp_final}")
    print("All integration tests passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
