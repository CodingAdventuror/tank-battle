#define _POSIX_C_SOURCE 200809L

#include "ui.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <ncurses.h>

#define UI_LOG_LINES 4
#define UI_LOG_WIDTH 192

static int active;
static const GameState *last_game;
static GameState last_game_state;
static int last_local_id;
static const char *last_transport;
static char log_lines[UI_LOG_LINES][UI_LOG_WIDTH];
static unsigned int log_count;

static void append_log(const char *line)
{
    unsigned int slot = log_count % UI_LOG_LINES;
    snprintf(log_lines[slot], sizeof(log_lines[slot]), "%s", line);
    log_count++;
}

int ui_init(int requested)
{
    int i;

    if (!requested || !isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        active = 0;
        return 0;
    }
    if (initscr() == NULL) {
        return -1;
    }
    active = 1;
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    if (has_colors()) {
        start_color();
        use_default_colors();
        init_pair(1, COLOR_WHITE, -1);
        init_pair(2, COLOR_RED, -1);
        init_pair(3, COLOR_GREEN, -1);
        init_pair(4, COLOR_YELLOW, -1);
        init_pair(5, COLOR_CYAN, -1);
        init_pair(6, COLOR_BLUE, -1);
        init_pair(7, COLOR_MAGENTA, -1);
    }
    for (i = 0; i < UI_LOG_LINES; i++) {
        log_lines[i][0] = '\0';
    }
    return 0;
}

int ui_is_active(void)
{
    return active;
}

static void draw_logs(int rows)
{
    int first = (int)log_count - UI_LOG_LINES;
    int i;
    int y = rows - 7;

    if (rows < 8) {
        return;
    }
    if (first < 0) {
        first = 0;
    }
    attrset(A_NORMAL);
    mvaddstr(y, 2, "JOURNAL DE COMBAT");
    for (i = first; i < (int)log_count; i++) {
        mvaddnstr(y + 1 + i - first, 2,
                  log_lines[(unsigned int)i % UI_LOG_LINES],
                  COLS > 4 ? COLS - 4 : 0);
    }
}

void ui_render_game(const GameState *game, int local_id, const char *transport)
{
    static const int player_colors[MAX_PLAYERS] = {2, 3, 4, 5};
    int rows;
    int cols;
    int map_x = 4;
    int map_y = 4;
    int panel_x = map_x + BOARD_W * 3 + 4;
    int x;
    int y;
    int i;

    if (!active || game == NULL) {
        return;
    }
    last_game_state = *game;
    last_game = &last_game_state;
    last_local_id = local_id;
    last_transport = transport;
    getmaxyx(stdscr, rows, cols);
    erase();

    if (rows < 24 || cols < 76) {
        attrset(A_BOLD);
        mvprintw(1, 2, "TANK DUEL // ARENE P2P");
        attrset(A_NORMAL);
        mvprintw(3, 2, "Agrandissez le terminal : 76 colonnes x 24 lignes minimum.");
        mvprintw(5, 2, "Taille actuelle : %d colonnes x %d lignes.", cols, rows);
        draw_logs(rows);
        refresh();
        return;
    }

    attrset(A_BOLD | COLOR_PAIR(1));
    mvprintw(0, 2, " TANK DUEL  /  ARENE P2P ");
    attrset(A_NORMAL);
    mvprintw(1, 2, "PARTIE %u   CARTE : %s   RESEAU : %s",
             game->game_id, game_map_name(game->map_id), transport);
    if (game->finished) {
        if (game->winner >= 0) {
            attrset(A_BOLD | COLOR_PAIR(player_colors[game->winner]));
            mvprintw(2, 2, "PARTIE TERMINEE  //  P%d GAGNE", game->winner);
        } else {
            attrset(A_BOLD | COLOR_PAIR(4));
            mvaddstr(2, 2, "PARTIE TERMINEE  //  MATCH NUL");
        }
    } else if (game->current == local_id) {
        attrset(A_BOLD | COLOR_PAIR(3));
        mvprintw(2, 2, "A VOUS DE JOUER  //  TOUR %u", game->turn);
    } else {
        attrset(A_BOLD);
        mvprintw(2, 2, "TOUR %u  //  P%d JOUE",
                 game->turn, game->current);
    }
    attrset(A_NORMAL);

    mvaddstr(map_y - 1, map_x, "   0  1  2  3  4  5  6  7  8  9 10");
    for (y = 0; y < BOARD_H; y++) {
        mvprintw(map_y + y, map_x - 3, "%2d", y);
        for (x = 0; x < BOARD_W; x++) {
            int tank_id = -1;
            int flag_id = -1;
            const char *tile;
            for (i = 0; i < game->nplayers; i++) {
                if (game->tanks[i].alive && game->tanks[i].x == x &&
                    game->tanks[i].y == y) {
                    tank_id = i;
                    break;
                }
            }
            for (i = 0; i < game->nplayers; i++) {
                if (game->flags[i].alive && game->flags[i].x == x &&
                    game->flags[i].y == y) {
                    flag_id = i;
                    break;
                }
            }
            if (tank_id >= 0) {
                tile = "P0 ";
                if (tank_id == 1) tile = "P1 ";
                if (tank_id == 2) tile = "P2 ";
                if (tank_id == 3) tile = "P3 ";
                if (flag_id == tank_id) {
                    tile = tank_id == 0 ? "P0F" :
                           tank_id == 1 ? "P1F" :
                           tank_id == 2 ? "P2F" : "P3F";
                } else if (flag_id >= 0) {
                    tile = tank_id == 0 ? "P0*" :
                           tank_id == 1 ? "P1*" :
                           tank_id == 2 ? "P2*" : "P3*";
                }
                attrset(A_BOLD | COLOR_PAIR(player_colors[tank_id]));
            } else if (flag_id >= 0) {
                tile = "F0 ";
                if (flag_id == 1) tile = "F1 ";
                if (flag_id == 2) tile = "F2 ";
                if (flag_id == 3) tile = "F3 ";
                attrset(A_BOLD | COLOR_PAIR(player_colors[flag_id]));
            } else if (game->board[y][x] == '#') {
                tile = "## ";
                attrset(A_BOLD | COLOR_PAIR(6));
            } else {
                tile = " . ";
                attrset(A_DIM);
            }
            mvaddstr(map_y + y, map_x + x * 3, tile);
        }
    }
    attrset(A_NORMAL);

    mvaddstr(3, panel_x, "ETAT DES JOUEURS");
    for (i = 0; i < game->nplayers; i++) {
        const Tank *tank = &game->tanks[i];
        int y0 = 5 + i * 3;
        attrset(A_BOLD | COLOR_PAIR(player_colors[i]));
        mvprintw(y0, panel_x, "P%d", i);
        attrset(A_NORMAL);
        if (tank->alive) {
            mvprintw(y0, panel_x + 4, "PV %d  (%d,%d)",
                     tank->hp, tank->x, tank->y);
            mvaddstr(y0 + 1, panel_x + 4, tank->hp == 2 ? "[##]" : "[#-]");
            mvprintw(y0 + 1, panel_x + 10, "DRAPEAU %s",
                     game->flags[i].alive ? "INTACT" : "PERDU");
            if (game->current == i) {
                attrset(A_BOLD);
                mvaddstr(y0 + 1, panel_x + 22, "< JOUE");
                attrset(A_NORMAL);
            }
        } else {
            attrset(A_DIM);
            mvprintw(y0, panel_x + 4, "ELIMINE  DRAPEAU %s",
                     game->flags[i].alive ? "INTACT" : "PERDU");
            attrset(A_NORMAL);
        }
    }
    mvaddstr(17, panel_x, "COMMANDES");
    mvaddstr(18, panel_x, "W/A/S/D ou fleches : bouger");
    mvaddstr(19, panel_x, "I/J/K/L : tirs directionnels");
    mvaddstr(20, panel_x, "P#F / F# : drapeau de base");
    mvaddstr(21, panel_x, "Q       quitter");

    draw_logs(rows);
    attrset(A_REVERSE);
    if (game->finished) {
        mvaddstr(rows - 2, 2, " PARTIE TERMINEE | Entree ou Q pour quitter ");
    } else {
        mvaddstr(rows - 2, 2, " Fleches/WASD : bouger | IJKL : tirer | Entree : commande | Q : quitter ");
    }
    attrset(A_NORMAL);
    clrtoeol();
    refresh();
}

void ui_log(const char *format, ...)
{
    char line[UI_LOG_WIDTH];
    size_t len;
    va_list args;

    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[--len] = '\0';
    }
    append_log(line);
    if (!active) {
        fputs(line, stdout);
        fputc('\n', stdout);
        fflush(stdout);
    } else if (last_game != NULL) {
        ui_render_game(last_game, last_local_id, last_transport);
    }
}

int ui_prompt(int player_id, char *input, size_t cap,
              UiIdleCallback idle_callback, void *idle_context)
{
    size_t len = 0;

    if (input == NULL || cap == 0) {
        return -1;
    }
    input[0] = '\0';
    if (!active) {
        printf("P%d> ", player_id);
        fflush(stdout);
        return fgets(input, (int)cap, stdin) == NULL ? -1 : 0;
    }

    timeout(100);
    for (;;) {
        int rows;
        int ch;
        int cols;
        getmaxyx(stdscr, rows, cols);
        attrset(A_BOLD);
        mvprintw(rows - 1, 2, "P%d> %s", player_id, input);
        clrtoeol();
        attrset(A_NORMAL);
        refresh();
        ch = getch();
        if (ch == ERR) {
            if (idle_callback != NULL) {
                idle_callback(idle_context);
            }
            continue;
        }
        if (len == 0) {
            const char *command = NULL;
            if (ch == 'w' || ch == 'W' || ch == KEY_UP) command = "up";
            if (ch == 'd' || ch == 'D' || ch == KEY_RIGHT) command = "right";
            if (ch == 's' || ch == 'S' || ch == KEY_DOWN) command = "down";
            if (ch == 'a' || ch == 'A' || ch == KEY_LEFT) command = "left";
            if (ch == 'i' || ch == 'I') command = "fire-up";
            if (ch == 'l' || ch == 'L') command = "fire-right";
            if (ch == 'k' || ch == 'K') command = "fire-down";
            if (ch == 'j' || ch == 'J') command = "fire-left";
            if (ch == 'q' || ch == 'Q') command = "q";
            if (command != NULL) {
                snprintf(input, cap, "%s", command);
                timeout(-1);
                return 0;
            }
        }
        if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            input[len] = '\0';
            timeout(-1);
            return 0;
        }
        if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
            if (len > 0) {
                input[--len] = '\0';
            }
        } else if (isprint((unsigned char)ch) && len + 1 < cap &&
                   len + 8 < (size_t)cols) {
            input[len++] = (char)ch;
            input[len] = '\0';
        }
    }
}

int ui_poll_quit(void)
{
    int ch;
    int quit = 0;

    if (!active) {
        return 0;
    }
    timeout(0);
    while ((ch = getch()) != ERR) {
        if (ch == 'q' || ch == 'Q') {
            quit = 1;
        }
    }
    timeout(100);
    return quit;
}

void ui_wait_for_exit(void)
{
    int ch;

    if (!active) {
        return;
    }
    flushinp();
    timeout(-1);
    do {
        ch = getch();
    } while (ch != ERR && ch != 'q' && ch != 'Q' &&
             ch != '\n' && ch != '\r' && ch != KEY_ENTER);
    timeout(100);
}

void ui_shutdown(void)
{
    if (active) {
        endwin();
        active = 0;
    }
}
