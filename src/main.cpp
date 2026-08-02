// Snake — C++ (SDL2) compiled to WebAssembly via Emscripten.
// Novel mechanic: "Time Rewind" — on a crash you can rewind a couple seconds
// and keep playing, using limited rewind charges. Golden apples grant charges.
#include <SDL.h>
#include <emscripten.h>
#include <vector>
#include <cstdlib>
#include <cmath>
#include <string>

static const int COLS = 24, ROWS = 24, CELL = 24;
static const int WIN_W = COLS * CELL, WIN_H = ROWS * CELL;
static const int HISTORY = 240;      // stored past states
static const int REWIND_STEPS = 16;  // how far one rewind jumps back

struct P { int x, y; };

struct Snapshot {
    std::vector<P> snake;
    int dirx, diry;
    P food;
    bool gold;
    int score;
    double stepMs;
};

static SDL_Window*   gWin = nullptr;
static SDL_Renderer* gRen = nullptr;

static std::vector<P> snake;
static int dirx, diry, pdx, pdy;
static P food;
static bool foodGold = false;
static int score = 0, best = 0, rewinds = 3;
static bool crashed = false, over = false, paused = false;
static double stepMs = 140.0, acc = 0.0, lastNow = 0.0;
static std::vector<Snapshot> hist;

// ---- Home screen + skin customization ----
enum GState { MENU, PLAYING };
static GState state = MENU;
static int skin = 0;   // chosen on the home screen (set from JS)
static int difficulty = 1;      // 0 easy, 1 normal, 2 hard
static bool wrap = false;       // wrap-around (portal) walls
static int speedStep = 4;       // ms shaved off per apple
static std::vector<P> obstacles;

struct Col { Uint8 r, g, b; };

static Col hsv2rgb(float h, float s, float v) {
    float c = v * s;
    float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c, r = 0, g = 0, b = 0;
    if (h < 60)       { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else              { r = c; b = x; }
    return { (Uint8)((r + m) * 255), (Uint8)((g + m) * 255), (Uint8)((b + m) * 255) };
}

static Col headCol() {
    switch (skin) {
        case 1: return {88, 176, 240};
        case 2: return {255, 154, 90};
        case 3: return {255, 92, 240};
        case 4: return {235, 235, 240};
        case 5: return {255, 255, 255};
        default: return {120, 220, 120};
    }
}

static Col bodyCol(int i) {
    if (skin == 5) return hsv2rgb((float)((i * 14) % 360), 0.72f, 0.92f);
    Col base;
    switch (skin) {
        case 1: base = {60, 150, 230}; break;
        case 2: base = {230, 130, 60}; break;
        case 3: base = {210, 70, 205}; break;
        case 4: base = {175, 175, 190}; break;
        default: base = {70, 200, 90}; break;
    }
    float f = 1.0f - i * 0.02f; if (f < 0.5f) f = 0.5f;
    return { (Uint8)(base.r * f), (Uint8)(base.g * f), (Uint8)(base.b * f) };
}

// ---- JS bridges (HUD + overlay + best score via DOM/localStorage) ----
static void updateHud() {
    EM_ASM({
        document.getElementById('score').textContent = $0;
        document.getElementById('length').textContent = $1;
        document.getElementById('best').textContent = $2;
        document.getElementById('rewinds').textContent = $3;
    }, score, (int)snake.size(), best, rewinds);
}

static void setOverlay(const char* title, const char* sub) {
    EM_ASM({
        var o = document.getElementById('overlay');
        var t = UTF8ToString($0);
        if (t === '') { o.style.display = 'none'; return; }
        o.style.display = 'flex';
        document.getElementById('otitle').textContent = t;
        document.getElementById('osub').textContent = UTF8ToString($1);
    }, title, sub);
}

static int loadBest() {
    return EM_ASM_INT({ return parseInt(localStorage.getItem('snakeBest') || '0'); });
}
static void saveBest() {
    EM_ASM({ localStorage.setItem('snakeBest', '' + $0); }, best);
}
static void playSfx(const char* k) {
    EM_ASM({ if (window.sfx) window.sfx(UTF8ToString($0)); }, k);
}

static void refreshOverlay() {
    if (over) {
        setOverlay("GAME OVER", ("Score " + std::to_string(score) +
                   "  -  press Enter / tap to restart").c_str());
    } else if (crashed) {
        setOverlay("CRASH!", ("Press R to rewind time (" + std::to_string(rewinds) +
                   " left)  or  Enter to give up").c_str());
    } else if (paused) {
        setOverlay("PAUSED", "Press P to resume");
    } else {
        setOverlay("", "");
    }
}

static void spawnFood() {
    bool on;
    do {
        food.x = rand() % COLS;
        food.y = rand() % ROWS;
        on = false;
        for (const auto& s : snake) if (s.x == food.x && s.y == food.y) { on = true; break; }
        if (!on) for (const auto& o : obstacles) if (o.x == food.x && o.y == food.y) { on = true; break; }
    } while (on);
    foodGold = (rand() % 100) < 14;   // ~14% chance of a golden apple
}

static void genObstacles() {
    obstacles.clear();
    if (difficulty < 2) return;   // obstacles only on Hard
    int cy = ROWS / 2;
    int tries = 0;
    while ((int)obstacles.size() < 10 && tries < 500) {
        tries++;
        P o{ rand() % COLS, rand() % ROWS };
        if (o.y >= cy - 1 && o.y <= cy + 1) continue;   // keep the start row clear
        if (o.x < 2 || o.x >= COLS - 2) continue;
        bool dup = false;
        for (const auto& e : obstacles) if (e.x == o.x && e.y == o.y) { dup = true; break; }
        if (!dup) obstacles.push_back(o);
    }
}

static void reset() {
    snake.clear();
    int cx = COLS / 2, cy = ROWS / 2;
    snake.push_back({cx, cy});
    snake.push_back({cx - 1, cy});
    snake.push_back({cx - 2, cy});
    dirx = 1; diry = 0; pdx = 1; pdy = 0;
    score = 0;
    rewinds = 3;
    crashed = over = paused = false;
    difficulty = EM_ASM_INT({ return (window.snakeDiff | 0); });
    wrap = EM_ASM_INT({ return (window.snakeWrap ? 1 : 0); }) != 0;
    stepMs = difficulty == 0 ? 170.0 : (difficulty == 2 ? 100.0 : 140.0);
    speedStep = difficulty == 0 ? 3 : (difficulty == 2 ? 6 : 4);
    acc = 0.0;
    hist.clear();
    genObstacles();
    spawnFood();
    updateHud();
    refreshOverlay();
}

static void setDir(int nx, int ny) {
    if (nx == -dirx && ny == -diry) return;   // can't reverse
    pdx = nx; pdy = ny;
}

static void pushHistory() {
    Snapshot s{snake, dirx, diry, food, foodGold, score, stepMs};
    hist.push_back(std::move(s));
    if ((int)hist.size() > HISTORY) hist.erase(hist.begin());
}

static void doRewind() {
    if (hist.empty() || rewinds <= 0) return;
    int idx = (int)hist.size() - REWIND_STEPS;
    if (idx < 0) idx = 0;
    const Snapshot& s = hist[idx];
    snake = s.snake;
    dirx = s.dirx; diry = s.diry; pdx = s.dirx; pdy = s.diry;
    food = s.food; foodGold = s.gold;
    score = s.score; stepMs = s.stepMs;
    hist.resize(idx);            // discard rewound-past future
    rewinds--;
    crashed = false;
    acc = 0.0;
    playSfx("rewind");
    updateHud();
    refreshOverlay();
}

static void step() {
    pushHistory();
    dirx = pdx; diry = pdy;
    P head{snake[0].x + dirx, snake[0].y + diry};

    bool hitWall = false;
    if (wrap) {
        if (head.x < 0) head.x = COLS - 1; else if (head.x >= COLS) head.x = 0;
        if (head.y < 0) head.y = ROWS - 1; else if (head.y >= ROWS) head.y = 0;
    } else {
        hitWall = head.x < 0 || head.x >= COLS || head.y < 0 || head.y >= ROWS;
    }

    bool hitObstacle = false;
    if (!hitWall)
        for (const auto& o : obstacles) if (o.x == head.x && o.y == head.y) { hitObstacle = true; break; }

    bool grow = !hitWall && !hitObstacle && head.x == food.x && head.y == food.y;
    bool hitSelf = false;
    if (!hitWall && !hitObstacle) {
        for (int i = 0; i < (int)snake.size() - (grow ? 0 : 1); i++)
            if (snake[i].x == head.x && snake[i].y == head.y) { hitSelf = true; break; }
    }

    if (hitWall || hitObstacle || hitSelf) {
        playSfx("crash");
        if (rewinds > 0) { crashed = true; }
        else { over = true; if (score > best) { best = score; saveBest(); } }
        refreshOverlay();
        return;
    }

    snake.insert(snake.begin(), head);
    if (grow) {
        if (foodGold) { score += 30; if (rewinds < 9) rewinds++; playSfx("gold"); }
        else          { score += 10; if (stepMs > 55) stepMs -= speedStep; playSfx("eat"); }
        spawnFood();
    } else {
        snake.pop_back();
    }
    if (score > best) { best = score; saveBest(); }
    updateHud();
}

static void handleKey(SDL_Keycode k) {
    if (state == MENU) return;
    switch (k) {
        case SDLK_UP: case SDLK_w:    setDir(0, -1); break;
        case SDLK_DOWN: case SDLK_s:  setDir(0, 1); break;
        case SDLK_LEFT: case SDLK_a:  setDir(-1, 0); break;
        case SDLK_RIGHT: case SDLK_d: setDir(1, 0); break;
        case SDLK_p: if (!over && !crashed) { paused = !paused; refreshOverlay(); } break;
        case SDLK_r: if (crashed) doRewind(); break;
        case SDLK_RETURN: case SDLK_SPACE:
            if (over) reset();
            else if (crashed) { over = true; if (score > best) { best = score; saveBest(); } refreshOverlay(); }
            break;
    }
}

static void fillCell(int x, int y, int inset, Uint8 r, Uint8 g, Uint8 b) {
    SDL_Rect rc{ x * CELL + inset, y * CELL + inset, CELL - inset * 2, CELL - inset * 2 };
    SDL_SetRenderDrawColor(gRen, r, g, b, 255);
    SDL_RenderFillRect(gRen, &rc);
}

static void render() {
    // Checkerboard board.
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < COLS; x++) {
            if ((x + y) % 2 == 0) SDL_SetRenderDrawColor(gRen, 28, 28, 36, 255);
            else                  SDL_SetRenderDrawColor(gRen, 24, 24, 30, 255);
            SDL_Rect rc{ x * CELL, y * CELL, CELL, CELL };
            SDL_RenderFillRect(gRen, &rc);
        }
    // Obstacles (Hard mode).
    for (const auto& o : obstacles) fillCell(o.x, o.y, 2, 92, 92, 108);
    // Food (gold = rewind charge, red = normal).
    if (foodGold) fillCell(food.x, food.y, 2, 240, 200, 60);
    else          fillCell(food.x, food.y, 2, 220, 60, 70);
    // Snake (colors depend on the chosen skin).
    for (int i = 0; i < (int)snake.size(); i++) {
        Col c = (i == 0) ? headCol() : bodyCol(i);
        fillCell(snake[i].x, snake[i].y, 1, c.r, c.g, c.b);
    }
    SDL_RenderPresent(gRen);
}

static void mainLoop() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_KEYDOWN) handleKey(e.key.keysym.sym);
    }

    // Return-to-home request from the Home button.
    if (EM_ASM_INT({ return window.snakeHome ? 1 : 0; })) {
        EM_ASM({ window.snakeHome = false; window.snakeStart = false; });
        state = MENU; over = paused = crashed = false; setOverlay("", "");
    }

    if (state == MENU) {
        skin = EM_ASM_INT({ return (window.snakeSkin | 0); });   // live preview color
        if (EM_ASM_INT({ return window.snakeStart ? 1 : 0; })) {
            reset();
            state = PLAYING;
            lastNow = 0.0;
        } else {
            render();
            return;
        }
    }

    double now = emscripten_get_now();
    if (lastNow == 0.0) lastNow = now;
    double dt = now - lastNow;
    lastNow = now;
    if (!over && !paused && !crashed) {
        acc += dt;
        while (acc >= stepMs) { acc -= stepMs; if (crashed || over) break; step(); }
    }
    render();
}

int main() {
    SDL_Init(SDL_INIT_VIDEO);
    SDL_CreateWindowAndRenderer(WIN_W, WIN_H, 0, &gWin, &gRen);
    best = loadBest();
    srand((unsigned)SDL_GetTicks());
    reset();
    state = MENU;   // start on the home screen
    emscripten_set_main_loop(mainLoop, 0, 1);
    return 0;
}
