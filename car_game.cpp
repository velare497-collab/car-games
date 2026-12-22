// Car Games 3D - псевдо-3D аркадна гонка (SDL2 + SDL2_image + SDL2_ttf + SDL2_mixer).
//
// Керування в грі: A/D або стрілки - кермо, P - пауза, M - звук, F11 - повний екран, ESC - лобі.
// Лобі: ↑/↓ - вибір, ENTER - підтвердити, ESC - назад (слоти збереження, налаштування, гараж).
//
// Параметри командного рядка (для тестів): --autoplay[=dumb] --frames N --shot file.bmp
//                                          --seed N --start --lives N --paint N
//                                          --slot N --screen lobby|slots|settings|garage

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_mixer.h>
#include <SDL2/SDL_ttf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <random>
#include <string>
#include <vector>

namespace {

constexpr int WINDOW_W = 900;
constexpr int WINDOW_H = 600;
constexpr float DT = 1.0f / 60.0f;      // крок логіки (не залежить від частоти кадрів)

// --- камера / дорога --------------------------------------------------------------------------
constexpr int HORIZON_Y = 255;          // лінія горизонту на екрані
constexpr float CAM_K = 7.0f;           // "фокус": scale(z) = K / (z + K)
constexpr float ROAD_HALF_PX = 520.0f;  // піввисота дороги в пікселях при z = 0
constexpr float Z_FAR = 140.0f;         // дальність появи об'єктів
constexpr float PLAYER_Z = 2.0f;        // де на дорозі стоїть машина
constexpr int NUM_LANES = 5;
constexpr std::array<float, NUM_LANES> LANE_X = {-0.70f, -0.35f, 0.0f, 0.35f, 0.70f};

// --- гравець / правила --------------------------------------------------------------------------
constexpr float PLAYER_MAX_X = 0.88f;
constexpr float STEER_ACC = 9.5f;       // розгін керма (одиниць дороги / с^2)
constexpr float STEER_DAMP = 5.0f;      // "тертя" керма
constexpr float CAR_HALF_W = 0.20f;
constexpr float DRUM_HALF_W = 0.10f;
constexpr float COIN_HALF_W = 0.13f;
constexpr float HIT_Z = 1.0f;           // півглибина зони зіткнення
constexpr int START_LIVES = 3;
constexpr int MAX_LIVES = 5;
constexpr int NUM_FRAMES = 5;           // кадрів повороту у спрайт-листі фургона
constexpr int NUM_PAINTS = 4;
constexpr int NUM_DRUMS = 4;
constexpr int COIN_FRAMES = 8;

const char* const PAINT_FILES[NUM_PAINTS] = {"car_orange.png", "car_blue.png", "car_sand.png", "car_green.png"};
const char* const PAINT_NAMES[NUM_PAINTS] = {"Помаранчевий", "Синій", "Пісочний", "Зелений"};

constexpr int NUM_SLOTS = 3;
const char* const DIFF_NAMES[3] = {"Легка", "Звичайна", "Складна"};
const int DIFF_LIVES[3] = {5, 3, 2};
const float DIFF_SPEED[3] = {0.9f, 1.0f, 1.15f};

// Один слот збереження (профіль гравця)
struct Slot {
    bool used = false;
    int best = 0;       // найкращий результат
    int coins = 0;      // всього зібрано монет
    int games = 0;      // зіграно ігор
    int paint = 0;      // колір фургона
    int seconds = 0;    // час у грі
};

// Налаштування (спільні для всіх слотів)
struct Settings {
    int volume = 8;             // 0..10
    bool engine = true;         // звук двигуна
    bool fullscreen = false;
    int difficulty = 1;         // 0 легка, 1 звичайна, 2 складна
    bool showFps = false;
};

struct Options {
    bool autoplay = false;
    bool dumbBot = false;
    bool start = false;
    int maxFrames = 0;
    unsigned seed = 0;
    int lives = 0;              // 0 = за складністю
    int paint = -1;
    int slot = -1;
    std::string screen;
    std::string keys;           // тест: імітація клавіш (up,down,left,right,enter,esc,del,c,r,p)
    std::string shot;
};

struct Tex {
    SDL_Texture* t = nullptr;
    int w = 0;
    int h = 0;
};

enum class State { Lobby, Slots, Settings, Garage, Playing, Paused, GameOver };

struct Entity {
    enum Kind { Coin, Drum } kind = Coin;
    float x = 0, z = 0;
    int variant = 0;
    float phase = 0;
    bool alive = true;
};

struct Tree {
    float x = 0, z = 0;
    bool flip = false;
};

struct Particle {
    float x, y, vx, vy, life, maxLife, size;
    SDL_Color color;
};

inline int iround(float v) { return static_cast<int>(std::lround(v)); }
inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

}  // namespace

class Game {
public:
    explicit Game(const Options& opt) : opt_(opt), rng_(opt.seed ? opt.seed : std::random_device{}()) {}
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    ~Game() { shutdown(); }

    bool init();
    int run();

private:
    // ---- ініціалізація / ресурси ----
    bool findAssets();
    bool loadTex(Tex& out, const std::string& rel, bool required);
    void loadFonts();
    void loadSounds();
    void loadProfile();
    void saveProfile() const;
    void applySlot();
    void commitRun();
    void applyAudio();
    void applyFullscreen();
    void resetSettings();
    void changePaint(int d);
    void adjustSetting(int row, int dir);
    void goTo(State st, int sel = 0);
    void menuKey(SDL_Keycode key, bool& running);
    void leaveRun();
    bool inMenu() const {
        return state_ == State::Lobby || state_ == State::Slots || state_ == State::Settings || state_ == State::Garage;
    }
    int lives() const { return opt_.lives > 0 ? opt_.lives : DIFF_LIVES[set_.difficulty]; }
    float diffSpeed() const { return DIFF_SPEED[set_.difficulty]; }
    void shutdown();

    // ---- логіка ----
    void onKey(SDL_Keycode key, bool& running);
    void startGame();
    void endGame();
    void update();
    void stepWorld(float steer);
    float botSteer(bool dumb) const;
    void spawnPattern(float z0);
    void spawnCoin(int lane, float z);
    void spawnDrum(int lane, float z);
    bool occupied(float x, float z, float dz) const;
    void burst(float x, float y, SDL_Color c, int n, float power);
    void updateCurvature();
    int level() const { return 1 + coins_ / 10; }
    float rand01() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_); }
    int randInt(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng_); }

    // ---- малювання ----
    void render(bool takeShot);
    void drawSky();
    void drawRoad();
    void drawWorld();
    void drawCar(float scale, float cx, float bottom, bool menuPreview);
    void drawHud();
    void drawLobby();
    void drawSlots();
    void drawSettings();
    void drawGarage();
    void drawRow(int x, int y, int w, int h, const std::string& label, const std::string& value, bool sel);
    void drawMenuBackdrop(const char* title);
    void drawPauseOrOver();
    void drawParticles();
    void fill(float x, float y, float w, float h, SDL_Color c);
    void fillA(int x, int y, int w, int h, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
    void sprite(const Tex& tex, const SDL_Rect* src, float cx, float bottom, float w, float h, Uint8 alpha = 255);
    void text(const std::string& s, int x, int y, int font, SDL_Color c, int align = 0, Uint8 alpha = 255);
    void clearTextCache();
    bool saveShot(const std::string& path);

    float scaleAt(float z) const { return CAM_K / (z + CAM_K); }
    float yAt(float z) const { return HORIZON_Y + (WINDOW_H - HORIZON_Y) * scaleAt(z); }
    float curveX(float z) const {
        const float zc = std::min(z, Z_FAR);
        return curvature_ * 0.0128f * zc * zc;
    }
    float screenX(float roadX, float z) const { return WINDOW_W * 0.5f + curveX(z) + roadX * ROAD_HALF_PX * scaleAt(z); }

    // ---- дані ----
    Options opt_;
    std::mt19937 rng_;

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    bool vsync_ = false;
    bool audioOk_ = false;
    bool muted_ = false;
    bool ttfOk_ = false;
    bool imgOk_ = false;
    std::string assetDir_;
    std::string profilePath_;

    std::array<Tex, NUM_PAINTS> cars_{};
    Tex glow_, shadow_, coin_, sky_, tree_, title_;
    std::array<Tex, NUM_DRUMS> drums_{};
    TTF_Font* fonts_[3] = {nullptr, nullptr, nullptr};
    Mix_Chunk* sndCoin_ = nullptr;
    Mix_Chunk* sndHit_ = nullptr;
    Mix_Chunk* sndOver_ = nullptr;
    Mix_Chunk* sndStart_ = nullptr;
    Mix_Chunk* sndEngine_ = nullptr;

    struct CachedText {
        SDL_Texture* t;
        int w, h;
    };
    std::map<std::string, CachedText> textCache_;

    State state_ = State::Lobby;
    std::array<Slot, NUM_SLOTS> slots_{};
    Settings set_;
    int active_ = 0;                    // активний слот
    int sel_ = 0;                       // вибраний рядок у меню
    bool confirmDel_ = false;
    std::string slotMsg_;
    bool runActive_ = false;            // триває забіг, який ще не записано у слот
    float runTime_ = 0;
    int fps_ = 0;
    std::vector<Entity> entities_;
    std::vector<Tree> trees_;
    std::vector<Particle> particles_;

    float x_ = 0, vx_ = 0;              // позиція і швидкість по ширині дороги
    float speed_ = 24.0f;               // швидкість руху світу (одиниць/с)
    float dist_ = 0;                    // пройдена відстань
    float time_ = 0;
    float curvature_ = 0;
    float skyScroll_ = 0;
    float nextSpawn_ = 0;
    float nextTree_ = 0;
    float invuln_ = 0;
    float shake_ = 0;
    float flash_ = 0;                   // спалах задніх ліхтарів
    float toastTimer_ = 0;
    std::string toast_;
    int coins_ = 0;
    int best_ = 0;
    int lives_ = START_LIVES;
    int paint_ = 0;
    int frame_ = 0;
    int shotAtFrame_ = -1;
};

// =================================================================================================
//  Ініціалізація та ресурси
// =================================================================================================

static bool fileExists(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return f.good();
}

bool Game::findAssets() {
    std::vector<std::string> bases;
    if (char* b = SDL_GetBasePath()) {
        bases.push_back(b);
        SDL_free(b);
    }
    bases.push_back("./");
    bases.push_back("../");
    for (const auto& base : bases) {
        if (fileExists(base + "assets/car_orange.png")) {
            assetDir_ = base + "assets/";
            return true;
        }
    }
    return false;
}

bool Game::loadTex(Tex& out, const std::string& rel, bool required) {
    SDL_Texture* t = IMG_LoadTexture(renderer_, (assetDir_ + rel).c_str());
    if (!t) {
        if (required) std::fprintf(stderr, "Не вдалося завантажити %s: %s\n", rel.c_str(), IMG_GetError());
        return false;
    }
    out.t = t;
    SDL_QueryTexture(t, nullptr, nullptr, &out.w, &out.h);
    return true;
}

void Game::loadFonts() {
    const std::vector<std::string> regular = {
        assetDir_ + "fonts/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf", "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf"};
    const std::vector<std::string> bold = {
        assetDir_ + "fonts/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "C:\\Windows\\Fonts\\segoeuib.ttf", "C:\\Windows\\Fonts\\arialbd.ttf"};
    auto open = [](const std::vector<std::string>& list, int size) -> TTF_Font* {
        for (const auto& p : list)
            if (TTF_Font* f = TTF_OpenFont(p.c_str(), size)) return f;
        return nullptr;
    };
    fonts_[0] = open(regular, 19);
    fonts_[1] = open(bold, 26);
    fonts_[2] = open(bold, 54);
    if (!fonts_[0] || !fonts_[1] || !fonts_[2]) std::fprintf(stderr, "Шрифт не знайдено - текст не буде показано.\n");
}

void Game::loadSounds() {
    // Звук необов'язковий: якщо немає аудіопристрою, гра просто мовчить.
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "Аудіо вимкнено: %s\n", SDL_GetError());
        return;
    }
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 1024) != 0) {
        std::fprintf(stderr, "Аудіо вимкнено: %s\n", Mix_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return;
    }
    audioOk_ = true;
    Mix_AllocateChannels(8);
    sndCoin_ = Mix_LoadWAV((assetDir_ + "sounds/coin.wav").c_str());
    sndHit_ = Mix_LoadWAV((assetDir_ + "sounds/hit.wav").c_str());
    sndOver_ = Mix_LoadWAV((assetDir_ + "sounds/gameover.wav").c_str());
    sndStart_ = Mix_LoadWAV((assetDir_ + "sounds/start.wav").c_str());
    sndEngine_ = Mix_LoadWAV((assetDir_ + "sounds/engine.wav").c_str());
    if (sndEngine_) Mix_VolumeChunk(sndEngine_, MIX_MAX_VOLUME / 5);
}

void Game::loadProfile() {
    char* pref = SDL_GetPrefPath("CarGames", "CarGames3D");
    const std::string dir = pref ? std::string(pref) : std::string();
    if (pref) SDL_free(pref);
    profilePath_ = dir + "profile.cfg";

    std::ifstream in(profilePath_);
    if (in) {
        std::string line;
        while (std::getline(in, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = line.substr(0, eq);
            std::istringstream v(line.substr(eq + 1));
            int a = 0;
            if (k == "active") { if (v >> a) active_ = std::max(0, std::min(NUM_SLOTS - 1, a)); }
            else if (k == "volume") { if (v >> a) set_.volume = std::max(0, std::min(10, a)); }
            else if (k == "engine") { if (v >> a) set_.engine = a != 0; }
            else if (k == "fullscreen") { if (v >> a) set_.fullscreen = a != 0; }
            else if (k == "difficulty") { if (v >> a) set_.difficulty = std::max(0, std::min(2, a)); }
            else if (k == "fps") { if (v >> a) set_.showFps = a != 0; }
            else if (k.size() == 5 && k.compare(0, 4, "slot") == 0 && k[4] >= '0' && k[4] < '0' + NUM_SLOTS) {
                Slot sl;
                sl.used = true;
                v >> sl.best >> sl.coins >> sl.games >> sl.paint >> sl.seconds;
                sl.best = std::max(0, sl.best);
                sl.coins = std::max(0, sl.coins);
                sl.games = std::max(0, sl.games);
                sl.seconds = std::max(0, sl.seconds);
                sl.paint = std::max(0, std::min(NUM_PAINTS - 1, sl.paint));
                slots_[k[4] - '0'] = sl;
            }
        }
    } else {
        // міграція зі старого формату (savegame.txt: рекорд і колір)
        std::ifstream old(dir + "savegame.txt");
        int best = 0, paint = 0;
        if (old >> best) {
            slots_[0].used = true;
            slots_[0].best = std::max(0, best);
            if (old >> paint) slots_[0].paint = std::max(0, std::min(NUM_PAINTS - 1, paint));
        }
    }
    if (opt_.slot >= 0) active_ = std::min(NUM_SLOTS - 1, opt_.slot);
    slots_[active_].used = true;        // активний слот завжди існує
}

void Game::saveProfile() const {
    std::ofstream out(profilePath_);
    if (!out) return;
    out << "active=" << active_ << "\n"
        << "volume=" << set_.volume << "\n"
        << "engine=" << (set_.engine ? 1 : 0) << "\n"
        << "fullscreen=" << (set_.fullscreen ? 1 : 0) << "\n"
        << "difficulty=" << set_.difficulty << "\n"
        << "fps=" << (set_.showFps ? 1 : 0) << "\n";
    for (int i = 0; i < NUM_SLOTS; ++i) {
        const Slot& sl = slots_[i];
        if (!sl.used) continue;
        out << "slot" << i << "=" << sl.best << " " << sl.coins << " " << sl.games << " " << sl.paint << " "
            << sl.seconds << "\n";
    }
}

// Підтягує дані активного слота у гру
void Game::applySlot() {
    best_ = slots_[active_].best;
    paint_ = std::max(0, std::min(NUM_PAINTS - 1, slots_[active_].paint));
}

// Записує результат забігу в активний слот
void Game::commitRun() {
    if (!runActive_) return;
    runActive_ = false;
    Slot& sl = slots_[active_];
    sl.best = std::max(sl.best, coins_);
    sl.coins += coins_;
    if (coins_ > 0 || runTime_ > 3.0f) ++sl.games;
    sl.seconds += iround(runTime_);
    best_ = sl.best;
    saveProfile();
}

void Game::applyAudio() {
    if (!audioOk_) return;
    Mix_Volume(-1, muted_ ? 0 : set_.volume * MIX_MAX_VOLUME / 10);
}

void Game::applyFullscreen() {
    if (window_) SDL_SetWindowFullscreen(window_, set_.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

void Game::resetSettings() {
    set_ = Settings{};
    applyAudio();
    applyFullscreen();
    saveProfile();
}

void Game::changePaint(int d) {
    paint_ = (paint_ + NUM_PAINTS + d) % NUM_PAINTS;
    slots_[active_].paint = paint_;
    saveProfile();
}

void Game::goTo(State st, int sel) {
    state_ = st;
    sel_ = sel;
    confirmDel_ = false;
    slotMsg_.clear();
}

bool Game::init() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL init failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    window_ = SDL_CreateWindow("Car Games 3D", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WINDOW_W, WINDOW_H,
                               SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!window_) {
        std::fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        return false;
    }

    // Спершу апаратний рендерер з vsync, потім без vsync, потім програмний.
    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer_) {
        std::fprintf(stderr, "Renderer creation failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(renderer_, &info) == 0) vsync_ = (info.flags & SDL_RENDERER_PRESENTVSYNC) != 0;
    SDL_RenderSetLogicalSize(renderer_, WINDOW_W, WINDOW_H);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    if (!findAssets()) {
        std::fprintf(stderr, "Папку assets/ не знайдено. Запускай гру з її каталогу (де лежить assets/).\n");
        return false;
    }

    imgOk_ = (IMG_Init(IMG_INIT_PNG) & IMG_INIT_PNG) != 0;
    if (!imgOk_) {
        std::fprintf(stderr, "SDL_image без підтримки PNG: %s\n", IMG_GetError());
        return false;
    }
    if (SDL_Surface* icon = IMG_Load((assetDir_ + "icon.png").c_str())) {
        SDL_SetWindowIcon(window_, icon);
        SDL_FreeSurface(icon);
    }

    bool ok = true;
    for (int i = 0; i < NUM_PAINTS; ++i) ok &= loadTex(cars_[i], PAINT_FILES[i], true);
    for (int i = 0; i < NUM_DRUMS; ++i) ok &= loadTex(drums_[i], "obstacle" + std::to_string(i) + ".png", true);
    ok &= loadTex(glow_, "car_glow.png", true);
    ok &= loadTex(shadow_, "shadow.png", true);
    ok &= loadTex(coin_, "coin.png", true);
    ok &= loadTex(sky_, "sky.png", true);
    ok &= loadTex(tree_, "tree.png", true);
    ok &= loadTex(title_, "title.png", true);
    if (!ok) return false;
    SDL_SetTextureBlendMode(glow_.t, SDL_BLENDMODE_ADD);

    ttfOk_ = (TTF_Init() == 0);
    if (ttfOk_) loadFonts();
    else std::fprintf(stderr, "TTF init failed: %s\n", TTF_GetError());

    loadSounds();
    loadProfile();
    applySlot();
    if (opt_.paint >= 0) paint_ = opt_.paint % NUM_PAINTS;
    applyAudio();
    if (set_.fullscreen) applyFullscreen();
    return true;
}

void Game::clearTextCache() {
    for (auto& kv : textCache_)
        if (kv.second.t) SDL_DestroyTexture(kv.second.t);
    textCache_.clear();
}

void Game::shutdown() {
    clearTextCache();
    auto destroy = [](Tex& t) {
        if (t.t) SDL_DestroyTexture(t.t);
        t.t = nullptr;
    };
    for (auto& t : cars_) destroy(t);
    for (auto& t : drums_) destroy(t);
    destroy(glow_); destroy(shadow_); destroy(coin_); destroy(sky_); destroy(tree_); destroy(title_);

    if (audioOk_) {
        Mix_HaltChannel(-1);
        for (Mix_Chunk** c : {&sndCoin_, &sndHit_, &sndOver_, &sndStart_, &sndEngine_}) {
            if (*c) Mix_FreeChunk(*c);
            *c = nullptr;
        }
        Mix_CloseAudio();
        audioOk_ = false;
    }
    for (auto& f : fonts_) {
        if (f) TTF_CloseFont(f);
        f = nullptr;
    }
    if (ttfOk_) { TTF_Quit(); ttfOk_ = false; }
    if (imgOk_) { IMG_Quit(); imgOk_ = false; }
    if (renderer_) { SDL_DestroyRenderer(renderer_); renderer_ = nullptr; }
    if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
    SDL_Quit();
}

// =================================================================================================
//  Логіка гри
// =================================================================================================

void Game::updateCurvature() {
    curvature_ = 0.8f * (0.9f * std::sin(time_ * 0.21f) + 0.5f * std::sin(time_ * 0.07f + 1.3f));
}

bool Game::occupied(float x, float z, float dz) const {
    for (const auto& e : entities_)
        if (e.alive && std::fabs(e.x - x) < 0.2f && std::fabs(e.z - z) < dz) return true;
    return false;
}

void Game::spawnCoin(int lane, float z) {
    if (occupied(LANE_X[lane], z, 3.0f)) return;
    Entity e;
    e.kind = Entity::Coin;
    e.x = LANE_X[lane];
    e.z = z;
    e.phase = rand01() * 8.0f;
    entities_.push_back(e);
}

void Game::spawnDrum(int lane, float z) {
    Entity e;
    e.kind = Entity::Drum;
    e.x = LANE_X[lane];
    e.z = z;
    e.variant = randInt(0, NUM_DRUMS - 1);
    // Не залишаємо монети під бочкою.
    for (auto& o : entities_)
        if (o.kind == Entity::Coin && std::fabs(o.x - e.x) < 0.2f && std::fabs(o.z - z) < 3.0f) o.alive = false;
    entities_.erase(std::remove_if(entities_.begin(), entities_.end(), [](const Entity& o) { return !o.alive; }),
                    entities_.end());
    entities_.push_back(e);
}

void Game::spawnPattern(float z0) {
    const float r = rand01();
    const int lane = randInt(0, NUM_LANES - 1);
    if (r < 0.55f) {                                   // доріжка з монет
        const int n = randInt(3, 5);
        for (int i = 0; i < n; ++i) spawnCoin(lane, z0 + i * 4.5f);
    } else if (r < 0.90f) {                            // одна бочка
        spawnDrum(lane, z0);
    } else {                                           // дві сусідні (завжди залишається проїзд)
        const int l = randInt(0, NUM_LANES - 2);
        spawnDrum(l, z0);
        spawnDrum(l + 1, z0);
    }
}

void Game::burst(float x, float y, SDL_Color c, int n, float power) {
    for (int i = 0; i < n; ++i) {
        const float a = rand01() * 6.2831853f;
        const float v = power * (0.3f + rand01());
        Particle p;
        p.x = x; p.y = y;
        p.vx = std::cos(a) * v;
        p.vy = std::sin(a) * v - power * 0.6f;
        p.maxLife = p.life = 0.45f + rand01() * 0.4f;
        p.size = 3.0f + rand01() * 4.0f;
        p.color = c;
        particles_.push_back(p);
    }
}

void Game::startGame() {
    commitRun();                        // якщо перезапуск посеред гри - зберегти результат
    runActive_ = true;
    runTime_ = 0;
    state_ = State::Playing;
    entities_.clear();
    trees_.clear();
    particles_.clear();
    coins_ = 0;
    lives_ = lives();
    x_ = vx_ = 0;
    speed_ = 24.0f;
    dist_ = 0;
    invuln_ = shake_ = flash_ = 0;
    toastTimer_ = 0;
    nextSpawn_ = 0;
    nextTree_ = 0;
    for (float z = 40.0f; z < Z_FAR; z += 22.0f) spawnPattern(z + rand01() * 6.0f);
    for (float z = 6.0f; z < Z_FAR; z += 9.0f) {
        trees_.push_back({(1.45f + rand01() * 0.9f), z + rand01() * 3.0f, rand01() < 0.5f});
        trees_.push_back({-(1.45f + rand01() * 0.9f), z + 4.0f + rand01() * 3.0f, rand01() < 0.5f});
    }
    if (audioOk_) {
        if (sndStart_) Mix_PlayChannel(-1, sndStart_, 0);
        if (sndEngine_ && set_.engine) Mix_PlayChannel(0, sndEngine_, -1);
    }
}

void Game::endGame() {
    state_ = State::GameOver;
    commitRun();
    if (audioOk_) {
        Mix_HaltChannel(0);
        if (sndOver_) Mix_PlayChannel(-1, sndOver_, 0);
    }
}

float Game::botSteer(bool dumb) const {
    // Проста "ручна" логіка для --autoplay: вибирає найкращу смугу за 35 одиниць уперед.
    float bestCost = 1e9f, bestX = 0;
    for (int l = 0; l < NUM_LANES; ++l) {
        float cost = std::fabs(LANE_X[l] - x_) * 3.0f;
        for (const auto& e : entities_) {
            if (!e.alive || e.z < 0.5f || e.z > 45.0f || std::fabs(e.x - LANE_X[l]) > 0.2f) continue;
            const float urgency = 60.0f / (e.z + 3.0f);
            if (e.kind == Entity::Drum && !dumb) cost += 40.0f * urgency;
            if (e.kind == Entity::Coin) cost -= 4.0f * urgency;
        }
        if (cost < bestCost) { bestCost = cost; bestX = LANE_X[l]; }
    }
    return clampf((bestX - x_) * 7.0f - vx_ * 1.2f, -1.0f, 1.0f);
}

void Game::stepWorld(float steer) {
    const float dt = DT;
    time_ += dt;
    updateCurvature();

    runTime_ += dt;
    const float target = std::min(62.0f, 26.0f + 3.0f * (level() - 1)) * diffSpeed();
    speed_ += (target - speed_) * std::min(1.0f, dt * 1.5f);
    dist_ += speed_ * dt;
    skyScroll_ += curvature_ * speed_ * 0.35f * dt;

    // керування (з відцентровим зносом у поворотах)
    const float drift = -curvature_ * 0.9f * (speed_ / 30.0f);
    vx_ += (steer * STEER_ACC - STEER_DAMP * vx_ + drift) * dt;
    x_ += vx_ * dt;
    if (x_ > PLAYER_MAX_X) { x_ = PLAYER_MAX_X; vx_ *= -0.3f; }
    if (x_ < -PLAYER_MAX_X) { x_ = -PLAYER_MAX_X; vx_ *= -0.3f; }

    invuln_ = std::max(0.0f, invuln_ - dt);
    shake_ = std::max(0.0f, shake_ - dt);
    flash_ = std::max(0.0f, flash_ - dt);
    toastTimer_ = std::max(0.0f, toastTimer_ - dt);

    // рух і зіткнення (видалення тільки після циклу - жодних недійсних ітераторів)
    for (auto& e : entities_) {
        if (!e.alive) continue;
        e.z -= speed_ * dt;
        if (e.z < -2.0f) { e.alive = false; continue; }
        const float half = (e.kind == Entity::Coin) ? COIN_HALF_W : DRUM_HALF_W;
        if (std::fabs(e.z - PLAYER_Z) >= HIT_Z || std::fabs(e.x - x_) >= CAR_HALF_W + half) continue;

        const float sx = screenX(e.x, e.z);
        const float sy = yAt(e.z) - 40.0f;
        if (e.kind == Entity::Coin) {
            e.alive = false;
            ++coins_;
            best_ = std::max(best_, coins_);
            burst(sx, sy, {255, 215, 40, 255}, 12, 150.0f);
            if (audioOk_ && sndCoin_) Mix_PlayChannel(-1, sndCoin_, 0);
            if (coins_ % 25 == 0 && lives_ < MAX_LIVES) { ++lives_; toast_ = "+1 життя!"; toastTimer_ = 1.8f; }
            else if (coins_ % 10 == 0) { toast_ = "Рівень " + std::to_string(level()) + "!"; toastTimer_ = 1.5f; }
        } else if (invuln_ <= 0.0f) {
            e.alive = false;
            --lives_;
            invuln_ = 1.5f;
            shake_ = 0.35f;
            flash_ = 0.6f;
            burst(sx, sy, {170, 170, 170, 255}, 22, 260.0f);
            burst(sx, sy, {255, 140, 30, 255}, 10, 200.0f);
            if (audioOk_ && sndHit_) Mix_PlayChannel(-1, sndHit_, 0);
            if (lives_ <= 0) { endGame(); break; }
        }
    }
    entities_.erase(std::remove_if(entities_.begin(), entities_.end(), [](const Entity& e) { return !e.alive; }),
                    entities_.end());

    // нові об'єкти (відстань між ними росте зі швидкістю, щоб завжди встигнути перестроїтись)
    nextSpawn_ -= speed_ * dt;
    if (nextSpawn_ <= 0.0f) {
        spawnPattern(Z_FAR);
        const float gap = std::max(speed_ * 0.5f, 24.0f - 1.6f * (level() - 1));
        nextSpawn_ += gap * (0.85f + 0.3f * rand01());
    }

    // дерева вздовж дороги
    for (auto& t : trees_) t.z -= speed_ * dt;
    trees_.erase(std::remove_if(trees_.begin(), trees_.end(), [](const Tree& t) { return t.z < -3.0f; }), trees_.end());
    nextTree_ -= speed_ * dt;
    while (nextTree_ <= 0.0f) {
        const float side = rand01() < 0.5f ? -1.0f : 1.0f;
        trees_.push_back({side * (1.45f + rand01() * 0.9f), Z_FAR, rand01() < 0.5f});
        nextTree_ += 3.0f + rand01() * 6.0f;
    }
}

void Game::update() {
    ++frame_;
    for (auto& p : particles_) {
        p.life -= DT;
        p.x += p.vx * DT;
        p.y += p.vy * DT;
        p.vy += 520.0f * DT;
    }
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(), [](const Particle& p) { return p.life <= 0; }),
                     particles_.end());

    switch (state_) {
    case State::Lobby:
    case State::Slots:
    case State::Settings:
    case State::Garage:
        time_ += DT;
        updateCurvature();
        dist_ += 16.0f * DT;
        skyScroll_ += curvature_ * 6.0f * DT;
        break;
    case State::Playing: {
        float steer = 0;
        if (opt_.autoplay) {
            steer = botSteer(opt_.dumbBot);
        } else {
            const Uint8* ks = SDL_GetKeyboardState(nullptr);
            if (ks[SDL_SCANCODE_LEFT] || ks[SDL_SCANCODE_A]) steer -= 1.0f;
            if (ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D]) steer += 1.0f;
        }
        stepWorld(steer);
        break;
    }
    case State::GameOver:
        time_ += DT;
        speed_ *= 0.97f;
        dist_ += speed_ * DT;
        vx_ *= 0.9f;
        shake_ = std::max(0.0f, shake_ - DT);
        flash_ = std::max(0.0f, flash_ - DT);
        updateCurvature();
        for (auto& e : entities_) e.z -= speed_ * DT;
        for (auto& t : trees_) t.z -= speed_ * DT;
        break;
    case State::Paused:
        break;
    }
}

// Вихід із забігу в лобі
void Game::leaveRun() {
    commitRun();
    if (audioOk_) Mix_HaltChannel(0);
    goTo(State::Lobby, 0);
    speed_ = 24.0f;
    entities_.clear();
    trees_.clear();
    particles_.clear();
}

void Game::adjustSetting(int row, int dir) {
    switch (row) {
    case 0:
        set_.volume = std::max(0, std::min(10, set_.volume + dir));
        applyAudio();
        if (audioOk_ && sndCoin_ && !muted_) Mix_PlayChannel(-1, sndCoin_, 0);
        break;
    case 1: set_.engine = !set_.engine; break;
    case 2: set_.fullscreen = !set_.fullscreen; applyFullscreen(); break;
    case 3: set_.difficulty = (set_.difficulty + 3 + dir) % 3; break;
    case 4: set_.showFps = !set_.showFps; break;
    default: return;
    }
    saveProfile();
}

void Game::menuKey(SDL_Keycode key, bool& running) {
    const bool up = key == SDLK_UP || key == SDLK_w;
    const bool down = key == SDLK_DOWN || key == SDLK_s;
    const bool left = key == SDLK_LEFT || key == SDLK_a;
    const bool right = key == SDLK_RIGHT || key == SDLK_d;
    const bool ok = key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE;
    const bool back = key == SDLK_ESCAPE;
    const int dy = (down ? 1 : 0) - (up ? 1 : 0);
    const int dx = (right ? 1 : 0) - (left ? 1 : 0);
    if (key != SDLK_DELETE && key != SDLK_BACKSPACE) confirmDel_ = false;
    if (dy != 0 || dx != 0 || ok || back) slotMsg_.clear();

    switch (state_) {
    case State::Lobby:
        if (dy) sel_ = (sel_ + 5 + dy) % 5;
        else if (back) running = false;
        else if (sel_ == 1 && (dx || key == SDLK_c)) changePaint(dx < 0 ? -1 : 1);
        else if (ok) {
            switch (sel_) {
            case 0: startGame(); break;
            case 1: goTo(State::Garage); break;
            case 2: goTo(State::Slots, active_); break;
            case 3: goTo(State::Settings); break;
            default: running = false; break;
            }
        }
        break;

    case State::Garage:
        if (dx || key == SDLK_c) changePaint(dx < 0 ? -1 : 1);
        else if (ok || back) goTo(State::Lobby, 1);
        break;

    case State::Slots:
        if (dy) sel_ = (sel_ + NUM_SLOTS + dy) % NUM_SLOTS;
        else if (back) goTo(State::Lobby, 2);
        else if (ok) {
            if (!slots_[sel_].used) slots_[sel_] = Slot{true, 0, 0, 0, 0, 0};
            active_ = sel_;
            applySlot();
            saveProfile();
            goTo(State::Lobby, 0);
        } else if (key == SDLK_DELETE || key == SDLK_BACKSPACE) {
            if (!slots_[sel_].used) break;
            if (!confirmDel_) { confirmDel_ = true; break; }
            confirmDel_ = false;
            slots_[sel_] = Slot{};
            if (sel_ == active_) { slots_[active_].used = true; applySlot(); }   // активний слот просто обнуляється
            saveProfile();
            slotMsg_ = "Слот " + std::to_string(sel_ + 1) + " очищено";
        }
        break;

    case State::Settings:
        if (dy) sel_ = (sel_ + 7 + dy) % 7;
        else if (back) goTo(State::Lobby, 3);
        else if (sel_ <= 4 && dx) adjustSetting(sel_, dx);
        else if (ok) {
            if (sel_ >= 1 && sel_ <= 4) adjustSetting(sel_, 1);
            else if (sel_ == 5) { resetSettings(); slotMsg_ = "Налаштування скинуто"; }
            else if (sel_ == 6) goTo(State::Lobby, 3);
        }
        break;

    default:
        break;
    }
}

void Game::onKey(SDL_Keycode key, bool& running) {
    if (key == SDLK_F11) {
        set_.fullscreen = !set_.fullscreen;
        applyFullscreen();
        saveProfile();
        return;
    }
    if (key == SDLK_m) {
        muted_ = !muted_;
        applyAudio();
        return;
    }
    if (inMenu()) { menuKey(key, running); return; }

    switch (key) {
    case SDLK_ESCAPE:
        leaveRun();
        break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SPACE:
        if (state_ == State::GameOver) startGame();
        break;
    case SDLK_r:
        if (state_ == State::GameOver || state_ == State::Paused) startGame();
        break;
    case SDLK_p:
        if (state_ == State::Playing) { state_ = State::Paused; if (audioOk_) Mix_Pause(0); }
        else if (state_ == State::Paused) { state_ = State::Playing; if (audioOk_) Mix_Resume(0); }
        break;
    default:
        break;
    }
}

int Game::run() {
    bool running = true;
    const Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 last = SDL_GetPerformanceCounter();
    double acc = 0;
    int frames = 0;
    if (opt_.autoplay || opt_.start) startGame();
    else if (opt_.screen == "slots") goTo(State::Slots, active_);
    else if (opt_.screen == "settings") goTo(State::Settings);
    else if (opt_.screen == "garage") goTo(State::Garage);
    std::vector<SDL_Keycode> scripted;
    {
        std::istringstream ks(opt_.keys);
        std::string k;
        while (std::getline(ks, k, ',')) {
            if (k == "up") scripted.push_back(SDLK_UP);
            else if (k == "down") scripted.push_back(SDLK_DOWN);
            else if (k == "left") scripted.push_back(SDLK_LEFT);
            else if (k == "right") scripted.push_back(SDLK_RIGHT);
            else if (k == "enter") scripted.push_back(SDLK_RETURN);
            else if (k == "esc") scripted.push_back(SDLK_ESCAPE);
            else if (k == "del") scripted.push_back(SDLK_DELETE);
            else if (k == "c") scripted.push_back(SDLK_c);
            else if (k == "r") scripted.push_back(SDLK_r);
            else if (k == "p") scripted.push_back(SDLK_p);
        }
    }
    size_t scriptPos = 0;
    double fpsAcc = 0;
    int fpsFrames = 0;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = false;
            else if (e.type == SDL_KEYDOWN && !e.key.repeat) onKey(e.key.keysym.sym, running);
        }
        if (scriptPos < scripted.size() && frames % 3 == 2) onKey(scripted[scriptPos++], running);
        const Uint64 now = SDL_GetPerformanceCounter();
        double dt = static_cast<double>(now - last) / static_cast<double>(freq);
        last = now;
        if (dt > 0.25) dt = 0.25;                       // після паузи/перетягування вікна
        fpsAcc += dt;
        ++fpsFrames;
        if (fpsAcc >= 0.5) { fps_ = iround(static_cast<float>(fpsFrames / fpsAcc)); fpsAcc = 0; fpsFrames = 0; }

        if (opt_.maxFrames > 0) {                       // тестовий режим: рівно один крок на кадр
            update();
        } else {
            acc += dt;
            int steps = 0;
            while (acc >= DT && steps < 5) { update(); acc -= DT; ++steps; }
            if (steps == 5) acc = 0;
        }

        ++frames;
        const bool last_frame = opt_.maxFrames > 0 && frames >= opt_.maxFrames;
        render(last_frame && !opt_.shot.empty());
        if (last_frame) running = false;

        if (!vsync_ && opt_.maxFrames == 0) {           // ручне обмеження до 60 кадрів/с
            const double spent = static_cast<double>(SDL_GetPerformanceCounter() - now) / static_cast<double>(freq);
            if (spent < DT) SDL_Delay(static_cast<Uint32>((DT - spent) * 1000.0));
        }
        if (opt_.autoplay && state_ == State::GameOver && opt_.maxFrames == 0) startGame();
    }
    commitRun();
    saveProfile();
    return 0;
}

// =================================================================================================
//  Малювання
// =================================================================================================

void Game::fill(float x, float y, float w, float h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    SDL_Rect r{iround(x), iround(y), std::max(1, iround(w)), std::max(1, iround(h))};
    SDL_RenderFillRect(renderer_, &r);
}

void Game::fillA(int x, int y, int w, int h, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    SDL_SetRenderDrawColor(renderer_, r, g, b, a);
    SDL_Rect rc{x, y, w, h};
    SDL_RenderFillRect(renderer_, &rc);
}

void Game::sprite(const Tex& tex, const SDL_Rect* src, float cx, float bottom, float w, float h, Uint8 alpha) {
    if (!tex.t || w < 1.0f || h < 1.0f) return;
    SDL_Rect dst{iround(cx - w * 0.5f), iround(bottom - h), std::max(1, iround(w)), std::max(1, iround(h))};
    if (alpha != 255) SDL_SetTextureAlphaMod(tex.t, alpha);
    SDL_RenderCopy(renderer_, tex.t, src, &dst);
    if (alpha != 255) SDL_SetTextureAlphaMod(tex.t, 255);
}

void Game::text(const std::string& s, int x, int y, int font, SDL_Color c, int align, Uint8 alpha) {
    if (!ttfOk_ || !fonts_[font] || s.empty()) return;
    const std::string key = std::to_string(font) + ":" + s;
    auto it = textCache_.find(key);
    if (it == textCache_.end()) {
        if (textCache_.size() > 150) clearTextCache();
        CachedText ct{nullptr, 0, 0};
        SDL_Surface* surf = TTF_RenderUTF8_Blended(fonts_[font], s.c_str(), SDL_Color{255, 255, 255, 255});
        if (surf) {
            ct.t = SDL_CreateTextureFromSurface(renderer_, surf);
            ct.w = surf->w;
            ct.h = surf->h;
            SDL_FreeSurface(surf);
        }
        it = textCache_.emplace(key, ct).first;
    }
    const CachedText& ct = it->second;
    if (!ct.t) return;
    int dx = x;
    if (align == 1) dx = x - ct.w / 2;
    else if (align == 2) dx = x - ct.w;
    SDL_Rect shadow{dx + 2, y + 2, ct.w, ct.h};
    SDL_SetTextureColorMod(ct.t, 0, 0, 0);
    SDL_SetTextureAlphaMod(ct.t, static_cast<Uint8>(alpha * 0.65f));
    SDL_RenderCopy(renderer_, ct.t, nullptr, &shadow);
    SDL_Rect dst{dx, y, ct.w, ct.h};
    SDL_SetTextureColorMod(ct.t, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(ct.t, alpha);
    SDL_RenderCopy(renderer_, ct.t, nullptr, &dst);
}

void Game::drawSky() {
    fill(-10, -10, WINDOW_W + 20, HORIZON_Y + 20, SDL_Color{110, 170, 230, 255});
    const float w = static_cast<float>(sky_.w);
    float off = std::fmod(skyScroll_, w);
    if (off < 0) off += w;
    const int y = HORIZON_Y - sky_.h + 14;
    for (int i = -1; i <= 1; ++i) {
        SDL_Rect dst{iround(-off + i * w), y, sky_.w, sky_.h};
        if (dst.x + dst.w < -10 || dst.x > WINDOW_W + 10) continue;
        SDL_RenderCopy(renderer_, sky_.t, nullptr, &dst);
    }
}

void Game::drawRoad() {
    const int top = HORIZON_Y;
    const float span = static_cast<float>(WINDOW_H - top);
    fill(-10, top, WINDOW_W + 20, span + 10, SDL_Color{49, 134, 57, 255});

    constexpr int STRIP = 2;
    constexpr float BAND = 6.0f;
    for (int y = top; y < WINDOW_H; y += STRIP) {
        const float s = (y + STRIP * 0.5f - top) / span;
        if (s < 0.004f) continue;
        const float z = CAM_K / s - CAM_K;
        const float cx = WINDOW_W * 0.5f + curveX(z);
        const float rw = ROAD_HALF_PX * s;
        const float pxPerZ = span * CAM_K / ((z + CAM_K) * (z + CAM_K));
        const bool bands = pxPerZ * BAND > 3.0f;       // далеко смуги зливаються, щоб не мерехтіли
        const int ph = static_cast<int>(std::floor((z + dist_) / BAND)) & 1;

        if (bands) fill(-10, static_cast<float>(y), WINDOW_W + 20, STRIP, ph ? SDL_Color{44, 124, 52, 255} : SDL_Color{54, 142, 62, 255});
        const SDL_Color rumble = bands ? (ph ? SDL_Color{205, 45, 45, 255} : SDL_Color{236, 236, 236, 255})
                                       : SDL_Color{220, 140, 140, 255};
        const float rb = rw * 0.09f + 0.5f;
        fill(cx - rw - rb, static_cast<float>(y), rb, STRIP, rumble);
        fill(cx + rw, static_cast<float>(y), rb, STRIP, rumble);
        fill(cx - rw, static_cast<float>(y), rw * 2.0f, STRIP, bands && ph ? SDL_Color{78, 78, 84, 255} : SDL_Color{85, 85, 91, 255});

        if (bands && (static_cast<int>(std::floor((z + dist_) / 4.0f)) & 1) == 0) {
            const float lw = std::max(1.0f, rw * 0.022f);
            for (float bx : {-0.525f, -0.175f, 0.175f, 0.525f})
                fill(cx + bx * rw - lw * 0.5f, static_cast<float>(y), lw, STRIP, SDL_Color{235, 235, 235, 255});
        }
    }
    // дымка на горизонті
    for (int y = top - 8; y < top + 30; y += 2) {
        const float k = 1.0f - static_cast<float>(y - (top - 8)) / 38.0f;
        fillA(-10, y, WINDOW_W + 20, 2, 205, 228, 246, static_cast<Uint8>(150.0f * k));
    }
}

void Game::drawCar(float scale, float cx, float bottom, bool menuPreview) {
    const Tex& car = cars_[paint_];
    const int fw = car.w / NUM_FRAMES;
    const float vmax = STEER_ACC / STEER_DAMP;
    const float steer = menuPreview ? 0.0f : clampf(vx_ / vmax, -1.0f, 1.0f);
    const int frame = std::max(0, std::min(NUM_FRAMES - 1, iround(steer * 2.0f) + 2));
    const SDL_Rect src{frame * fw, 0, fw, car.h};
    const float w = fw * scale, h = car.h * scale;
    const float bob = menuPreview ? 0.0f : std::sin(time_ * 23.0f) * 0.8f * (speed_ / 40.0f);

    sprite(shadow_, nullptr, cx, bottom + h * 0.07f, w * 1.1f, w * 1.1f * shadow_.h / shadow_.w, 200);
    const bool blinkOff = !menuPreview && invuln_ > 0.0f && (static_cast<int>(invuln_ * 12.0f) & 1);
    if (blinkOff) return;
    sprite(car, &src, cx, bottom + bob, w, h);
    // задні ліхтарі світяться завжди трохи, а після удару спалахують
    const SDL_Rect gsrc{frame * (glow_.w / NUM_FRAMES), 0, glow_.w / NUM_FRAMES, glow_.h};
    const float k = clampf(0.55f + flash_ * 2.0f, 0.0f, 1.0f);
    sprite(glow_, &gsrc, cx, bottom + bob, w, h, static_cast<Uint8>(255 * k));
}

void Game::drawWorld() {
    struct Item { float z; int type; int idx; };   // 0 дерево, 1 монета, 2 бочка
    std::vector<Item> items;
    items.reserve(entities_.size() + trees_.size());
    for (int i = 0; i < static_cast<int>(trees_.size()); ++i) items.push_back({trees_[i].z, 0, i});
    for (int i = 0; i < static_cast<int>(entities_.size()); ++i)
        items.push_back({entities_[i].z, entities_[i].kind == Entity::Coin ? 1 : 2, i});
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.z > b.z; });

    bool carDrawn = false;
    auto drawCarNow = [&]() {
        const float s = scaleAt(PLAYER_Z);
        drawCar(0.46f * ROAD_HALF_PX * s / (cars_[paint_].w / NUM_FRAMES), screenX(x_, PLAYER_Z), yAt(PLAYER_Z) + 10.0f, false);
        carDrawn = true;
    };
    for (const Item& it : items) {
        if (!carDrawn && it.z < PLAYER_Z && !inMenu()) drawCarNow();
        if (it.z < 0.15f) continue;
        const float s = scaleAt(it.z);
        const float cx0 = screenX(it.type == 0 ? trees_[it.idx].x : entities_[it.idx].x, it.z);
        const float gy = yAt(it.z);
        const Uint8 fade = it.z > 105.0f ? static_cast<Uint8>(255.0f * clampf((Z_FAR - it.z) / 35.0f, 0.0f, 1.0f)) : 255;
        if (it.type == 0) {
            const Tree& t = trees_[it.idx];
            const float w = 0.42f * ROAD_HALF_PX * s;
            if (t.flip) {   // дзеркально для різноманітності
                SDL_Rect dst{iround(cx0 - w * 0.5f), iround(gy - w * 2.0f), std::max(1, iround(w)), std::max(1, iround(w * 2.0f))};
                if (fade != 255) SDL_SetTextureAlphaMod(tree_.t, fade);
                SDL_RenderCopyEx(renderer_, tree_.t, nullptr, &dst, 0.0, nullptr, SDL_FLIP_HORIZONTAL);
                SDL_SetTextureAlphaMod(tree_.t, 255);
            } else {
                sprite(tree_, nullptr, cx0, gy, w, w * 2.0f, fade);
            }
        } else if (it.type == 1) {
            const Entity& e = entities_[it.idx];
            const int f = static_cast<int>(time_ * 10.0f + e.phase) % COIN_FRAMES;
            const SDL_Rect src{f * 128, 0, 128, 128};
            const float w = 0.26f * ROAD_HALF_PX * s;
            sprite(coin_, &src, cx0, gy - w * 0.12f, w, w, fade);
        } else {
            const Entity& e = entities_[it.idx];
            const float w = 0.26f * ROAD_HALF_PX * s;
            const Tex& d = drums_[e.variant];
            sprite(shadow_, nullptr, cx0, gy + w * 0.08f, w * 0.95f, w * 0.30f, static_cast<Uint8>(fade * 0.7f));
            sprite(d, nullptr, cx0, gy + w * 0.06f, w, w * d.h / d.w, fade);
        }
    }
    if (!carDrawn) {
        if (inMenu()) return;
        drawCarNow();
    }
}

void Game::drawParticles() {
    for (const auto& p : particles_) {
        const float k = clampf(p.life / p.maxLife, 0.0f, 1.0f);
        fillA(iround(p.x - p.size * 0.5f), iround(p.y - p.size * 0.5f), std::max(1, iround(p.size * k + 1.0f)),
              std::max(1, iround(p.size * k + 1.0f)), p.color.r, p.color.g, p.color.b, static_cast<Uint8>(255 * k));
    }
}

void Game::drawHud() {
    fillA(10, 10, 262, 96, 0, 0, 0, 120);
    text("Монети: " + std::to_string(coins_), 22, 14, 1, SDL_Color{255, 224, 90, 255});
    text("Рекорд: " + std::to_string(best_), 22, 50, 0, SDL_Color{255, 255, 255, 255});
    text("Рівень " + std::to_string(level()) + "  ·  " + std::to_string(iround(speed_ * 3.5f)) + " км/год", 22, 74, 0,
         SDL_Color{200, 230, 255, 255});

    const Tex& car = cars_[paint_];
    const int fw = car.w / NUM_FRAMES;
    const SDL_Rect src{2 * fw, 0, fw, car.h};
    const float iw = 50.0f, ih = iw * car.h / fw;
    for (int i = 0; i < MAX_LIVES; ++i) {
        if (i >= std::max(lives(), lives_)) continue;
        SDL_SetTextureColorMod(car.t, i < lives_ ? 255 : 0, i < lives_ ? 255 : 0, i < lives_ ? 255 : 0);
        sprite(car, &src, WINDOW_W - 36.0f - i * 56.0f, 12.0f + ih, iw, ih, i < lives_ ? 255 : 90);
        SDL_SetTextureColorMod(car.t, 255, 255, 255);
    }
    if (toastTimer_ > 0.0f)
        text(toast_, WINDOW_W / 2, 120, 1, SDL_Color{255, 255, 255, 255}, 1,
             static_cast<Uint8>(255 * clampf(toastTimer_ * 2.0f, 0.0f, 1.0f)));
}

static const SDL_Color C_WHITE{255, 255, 255, 255};
static const SDL_Color C_GOLD{255, 224, 90, 255};
static const SDL_Color C_SOFT{210, 220, 235, 255};

void Game::drawMenuBackdrop(const char* title) {
    fillA(0, 0, WINDOW_W, WINDOW_H, 6, 14, 30, 150);
    text(title, WINDOW_W / 2, 18, 2, C_WHITE, 1);
}

void Game::drawRow(int x, int y, int w, int h, const std::string& label, const std::string& value, bool sel) {
    if (sel) {
        fillA(x, y, w, h, 255, 200, 60, 70);
        fillA(x, y, 4, h, 255, 210, 80, 255);
    } else {
        fillA(x, y, w, h, 0, 0, 0, 100);
    }
    const SDL_Color c = sel ? SDL_Color{255, 230, 140, 255} : SDL_Color{225, 232, 245, 255};
    text(label, x + 18, y + (h - 30) / 2, 1, c);
    if (!value.empty()) text(value, x + w - 18, y + (h - 30) / 2, 1, c, 2);
}

void Game::drawLobby() {
    drawMenuBackdrop("CAR GAMES 3D");
    const float ts = 410.0f;
    SDL_Rect td{26, 100, iround(ts), iround(ts)};
    SDL_RenderCopy(renderer_, title_.t, nullptr, &td);

    const Slot& sl = slots_[active_];
    const int px = 470, pw = 410;
    fillA(px, 100, pw, 64, 0, 0, 0, 130);
    text("Слот " + std::to_string(active_ + 1), px + 18, 106, 1, C_GOLD);
    text("Рекорд: " + std::to_string(sl.best) + "  ·  Складність: " + DIFF_NAMES[set_.difficulty], px + 18, 138, 0, C_SOFT);

    static const char* const labels[5] = {"Грати", "Гараж", "Слоти збереження", "Налаштування", "Вийти"};
    for (int i = 0; i < 5; ++i) {
        std::string val;
        if (i == 1) val = PAINT_NAMES[paint_];
        drawRow(px, 180 + i * 58, pw, 50, labels[i], val, sel_ == i);
    }
    const Uint8 pulse = static_cast<Uint8>(170 + 85 * std::sin(time_ * 4.0f));
    text("ENTER — вибрати", WINDOW_W / 2, 520, 1, C_WHITE, 1, pulse);
    text("↑ ↓ вибір · ENTER підтвердити · ESC вийти · M звук · F11 екран", WINDOW_W / 2, 562, 0, SDL_Color{200, 215, 235, 255}, 1);
}

void Game::drawGarage() {
    drawMenuBackdrop("Гараж");
    fillA(255, 100, 390, 340, 0, 0, 0, 120);
    drawCar(0.92f, 450.0f, 340.0f, true);
    text("◄", 280, 362, 2, C_WHITE);
    text("►", 620, 362, 2, C_WHITE, 2);
    text(PAINT_NAMES[paint_], 450, 366, 1, SDL_Color{255, 210, 80, 255}, 1);
    text("Колір для слота " + std::to_string(active_ + 1) + ": ← → або C", 450, 406, 0, C_SOFT, 1);
    text("ENTER або ESC — назад", WINDOW_W / 2, 540, 0, C_SOFT, 1);
}

void Game::drawSlots() {
    drawMenuBackdrop("Слоти збереження");
    for (int i = 0; i < NUM_SLOTS; ++i) {
        const Slot& sl = slots_[i];
        const int x = 130, w = 640, h = 112, y = 90 + i * 128;
        const bool sel = sel_ == i;
        fillA(x, y, w, h, sel ? 255 : 0, sel ? 200 : 0, sel ? 60 : 0, sel ? 70 : 110);
        if (sel) {
            fillA(x, y, w, 3, 255, 210, 80, 255);
            fillA(x, y + h - 3, w, 3, 255, 210, 80, 255);
            fillA(x, y, 3, h, 255, 210, 80, 255);
            fillA(x + w - 3, y, 3, h, 255, 210, 80, 255);
        }
        text("Слот " + std::to_string(i + 1), x + 20, y + 10, 1, sel ? SDL_Color{255, 230, 140, 255} : C_WHITE);
        if (i == active_) text("[АКТИВНИЙ]", x + 140, y + 16, 0, SDL_Color{120, 230, 140, 255});
        if (sl.used) {
            text("Рекорд: " + std::to_string(sl.best), x + 20, y + 46, 1, C_GOLD);
            text("Монет усього: " + std::to_string(sl.coins) + "  ·  Ігор: " + std::to_string(sl.games) +
                     "  ·  Час: " + std::to_string(sl.seconds / 60) + " хв",
                 x + 20, y + 82, 0, C_SOFT);
            const Tex& car = cars_[std::max(0, std::min(NUM_PAINTS - 1, sl.paint))];
            const int fw = car.w / NUM_FRAMES;
            const SDL_Rect src{2 * fw, 0, fw, car.h};
            const float iw = 78.0f;
            sprite(car, &src, x + w - 62.0f, y + h - 6.0f, iw, iw * car.h / fw);
        } else {
            text("Порожній — ENTER, щоб створити", x + 20, y + 56, 0, SDL_Color{170, 185, 205, 255});
        }
    }
    if (confirmDel_)
        text("Натисніть DEL ще раз, щоб видалити слот " + std::to_string(sel_ + 1) + " (інша клавіша — скасувати)", WINDOW_W / 2, 490, 0,
             SDL_Color{255, 130, 110, 255}, 1);
    else if (!slotMsg_.empty())
        text(slotMsg_, WINDOW_W / 2, 490, 0, SDL_Color{120, 230, 140, 255}, 1);
    text("↑ ↓ вибір · ENTER обрати · DEL видалити · ESC назад", WINDOW_W / 2, 545, 0, C_SOFT, 1);
}

void Game::drawSettings() {
    drawMenuBackdrop("Налаштування");
    static const char* const labels[7] = {"Гучність", "Звук двигуна", "Повний екран", "Складність",
                                          "Лічильник FPS", "Скинути налаштування", "Назад"};
    static const char* const hints[7] = {"Загальна гучність ефектів і двигуна (M — вимкнути звук)",
                                         "Постійний гул двигуна під час гри",
                                         "Також перемикається клавішею F11",
                                         "Легка: 5 життів, повільніше · Складна: 2 життя, швидше",
                                         "Показувати кадри за секунду в кутку екрана",
                                         "Повернути значення за замовчуванням (слоти не змінюються)",
                                         "Повернутися в лобі"};
    for (int i = 0; i < 7; ++i) {
        std::string val;
        switch (i) {
        case 0: val = "◄ " + std::to_string(set_.volume) + " / 10 ►"; break;
        case 1: val = set_.engine ? "Увімк." : "Вимк."; break;
        case 2: val = set_.fullscreen ? "Увімк." : "Вимк."; break;
        case 3: val = std::string("◄ ") + DIFF_NAMES[set_.difficulty] + " ►"; break;
        case 4: val = set_.showFps ? "Увімк." : "Вимк."; break;
        default: break;
        }
        drawRow(150, 85 + i * 56, 600, 48, labels[i], val, sel_ == i);
    }
    if (!slotMsg_.empty()) text(slotMsg_, WINDOW_W / 2, 490, 0, SDL_Color{120, 230, 140, 255}, 1);
    else text(hints[sel_], WINDOW_W / 2, 490, 0, C_SOFT, 1);
    text("↑ ↓ вибір · ← → змінити · ENTER · ESC назад", WINDOW_W / 2, 545, 0, C_SOFT, 1);
}

void Game::drawPauseOrOver() {
    fillA(0, 0, WINDOW_W, WINDOW_H, 0, 0, 0, 130);
    fillA(220, 170, 460, 230, 10, 18, 34, 220);
    if (state_ == State::Paused) {
        text("ПАУЗА", WINDOW_W / 2, 200, 2, SDL_Color{255, 255, 255, 255}, 1);
        text("P - продовжити · R - спочатку · ESC - меню", WINDOW_W / 2, 320, 0, SDL_Color{210, 225, 240, 255}, 1);
    } else {
        text("Гру закінчено", WINDOW_W / 2, 195, 2, SDL_Color{255, 120, 100, 255}, 1);
        text("Монет зібрано: " + std::to_string(coins_), WINDOW_W / 2, 290, 1, SDL_Color{255, 224, 90, 255}, 1);
        text("Рекорд: " + std::to_string(best_), WINDOW_W / 2, 326, 0, SDL_Color{255, 255, 255, 255}, 1);
        text("R або ENTER - ще раз · ESC - меню", WINDOW_W / 2, 358, 0, SDL_Color{210, 225, 240, 255}, 1);
    }
}

bool Game::saveShot(const std::string& path) {
    SDL_RenderSetViewport(renderer_, nullptr);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, WINDOW_W, WINDOW_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return false;
    bool ok = SDL_RenderReadPixels(renderer_, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0 &&
              SDL_SaveBMP(s, path.c_str()) == 0;
    SDL_FreeSurface(s);
    return ok;
}

void Game::render(bool takeShot) {
    SDL_SetRenderDrawColor(renderer_, 12, 20, 12, 255);
    SDL_RenderClear(renderer_);

    // тряска екрана після удару
    SDL_Rect vp{0, 0, WINDOW_W, WINDOW_H};
    if (shake_ > 0.0f) {
        const float a = shake_ * 22.0f;
        vp.x = iround(std::sin(time_ * 90.0f) * a);
        vp.y = iround(std::cos(time_ * 77.0f) * a * 0.6f);
    }
    SDL_RenderSetViewport(renderer_, &vp);
    drawSky();
    drawRoad();
    drawWorld();
    drawParticles();
    SDL_RenderSetViewport(renderer_, nullptr);

    switch (state_) {
    case State::Lobby: drawLobby(); break;
    case State::Slots: drawSlots(); break;
    case State::Settings: drawSettings(); break;
    case State::Garage: drawGarage(); break;
    case State::Playing: drawHud(); break;
    case State::Paused: drawHud(); drawPauseOrOver(); break;
    case State::GameOver: drawHud(); drawPauseOrOver(); break;
    }
    if (set_.showFps) text("FPS: " + std::to_string(fps_), WINDOW_W - 10, WINDOW_H - 28, 0, SDL_Color{200, 255, 200, 255}, 2);
    if (takeShot && !saveShot(opt_.shot)) std::fprintf(stderr, "Не вдалося зберегти знімок: %s\n", SDL_GetError());
    SDL_RenderPresent(renderer_);
}

// =================================================================================================

static void usage() {
    std::puts("Car Games 3D\n"
              "  ./car_game                  звичайна гра\n"
              "  --autoplay[=dumb]           грає сама (dumb: ігнорує бочки)\n"
              "  --frames N --shot f.bmp     N кадрів, зберегти знімок і вийти\n"
              "  --start                     пропустити лобі\n"
              "  --slot N                    активний слот (0-2)\n"
              "  --screen lobby|slots|settings|garage  відкрити екран (для знімків)\n"
              "  --seed N --lives N --paint N");
}

int main(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](int& dst) { if (i + 1 < argc) dst = std::atoi(argv[++i]); };
        if (a == "--autoplay") opt.autoplay = true;
        else if (a == "--autoplay=dumb") { opt.autoplay = true; opt.dumbBot = true; }
        else if (a == "--start") opt.start = true;
        else if (a == "--frames") next(opt.maxFrames);
        else if (a == "--seed") { int v = 0; next(v); opt.seed = static_cast<unsigned>(v); }
        else if (a == "--lives") next(opt.lives);
        else if (a == "--paint") next(opt.paint);
        else if (a == "--slot") next(opt.slot);
        else if (a == "--keys" && i + 1 < argc) opt.keys = argv[++i];
        else if (a == "--screen" && i + 1 < argc) opt.screen = argv[++i];
        else if (a == "--shot" && i + 1 < argc) opt.shot = argv[++i];
        else if (a == "--help" || a == "-h") { usage(); return 0; }
        else { std::fprintf(stderr, "Невідомий параметр: %s\n", a.c_str()); usage(); return 2; }
    }
    Game game(opt);
    if (!game.init()) return 1;
    return game.run();
}
