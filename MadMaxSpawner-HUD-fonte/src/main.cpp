// MadMax Spawner - HUD novo. Lógica de jogo reconstruída do mm_spawner.asi 0.1 (ImmortanWork).
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <intrin.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "MinHook.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "entities.h"
#include "cheats.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

// ───────────── endereços do jogo ─────────────
static bool g_gog = false;
static uintptr_t A(uintptr_t gog, uintptr_t steam) { return g_gog ? gog : steam; }
template <class F> static F Fn(uintptr_t gog, uintptr_t steam) { return reinterpret_cast<F>(A(gog, steam)); }
static void* Deref(uintptr_t p) { return *reinterpret_cast<void**>(p); }

struct Request { std::string name; float dist, height, side; };
static std::mutex g_lock;
static std::deque<Request> g_queue;
static bool g_open = false;
static bool g_compact = true;   // o menu SEMPRE abre no modo compacto (jogo livre, teclado numérico)

// roda SOMENTE na thread do jogo
static void SpawnNow(const Request& r) {
    auto getMgr = Fn<void*(*)(void*)>(0x1400fbd30, 0x141c91250);
    void* mgr = Deref(A(0x141711b38, 0x1417f5338));
    if (!mgr || !getMgr(mgr)) return;
    uint32_t tmp = 0;
    uint32_t id = *Fn<uint32_t*(*)(uint32_t*)>(0x1405099d0, 0x14212b750)(&tmp);
    void* obj = ::operator new(0x98);
    Fn<void(*)(void*)>(0x1402e19d0, 0x141eb2410)(obj);
    auto b = static_cast<uint8_t*>(obj);
    *reinterpret_cast<uint32_t*>(b) = id;
    *reinterpret_cast<uint32_t*>(b + 4) = id;
    *reinterpret_cast<float*>(b + 8) = 90000.0f;
    b[0x4c] = 2;
    std::string res = r.name + ".ee";
    Fn<void(*)(void*, const char*)>(0x140548c60, 0x142171820)(obj, res.c_str());

    alignas(16) float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    auto player = static_cast<uint8_t*>(getMgr(mgr)) + 8;
    auto vt = *reinterpret_cast<void***>(player);
    reinterpret_cast<void(*)(void*, float*)>(vt[0xb0 / 8])(player, m);
    alignas(16) float q[4] = {};
    Fn<void(*)(float*, float*)>(0x1409f4470, 0x1429c91a0)(q, m);
    alignas(16) float in[4] = {r.side, r.height, -r.dist, 0}, out[4] = {};
    Fn<void(*)(float*, float*, float*)>(0x1409e1ba0, 0x1429b5340)(q, out, in);
    for (int i = 0; i < 3; i++) m[12 + i] += out[i];
    m[15] = 1.0f;
    static_cast<uint8_t*>(Deref(A(0x14171b678, 0x1417fee78)))[0x188] = 0;
    Fn<void(*)(void*, float*)>(0x140562eb0, 0x14218d5b0)(obj, m);
    Fn<void(*)(void*)>(0x1402e2320, 0x141eb2e10)(obj);
    ::operator delete(obj);
}

// trava/libera câmera, controle e cursor do jogo
static void ApplyGameInput(bool open) {
    auto in = static_cast<uint8_t*>(Deref(A(0x141711708, 0x1417f4ef0)));
    if (in) in[g_gog ? 0xf0 : 0x120] = !open;
    auto mouse = static_cast<uint8_t*>(Deref(A(0x1417116d0, 0x1417f4ec8)));
    if (!mouse) return;
    int want = open ? 0 : -1;
    int& cur = *reinterpret_cast<int*>(mouse + 0x1ec);
    if (cur != want) {
        cur = want;
        HWND w = *reinterpret_cast<HWND*>(A(0x1416e9bf0, 0x1417cb6e0) + 8);
        PostMessageA(w, WM_SETCURSOR, (WPARAM)w, 1);
    }
}

using TickFn = void(*)(void*, void*, void*, void*);
static TickFn oTick;
static void hkTick(void* a, void* b, void* c, void* d) {
    oTick(a, b, c, d);
    static bool applied = false;
    const bool want = g_open && !g_compact;   // compacto: o personagem continua andando
    if (applied != want) { applied = want; ApplyGameInput(applied); }
    Request r; bool has = false;
    {
        std::lock_guard<std::mutex> l(g_lock);
        if (!g_queue.empty()) { r = g_queue.front(); g_queue.pop_front(); has = true; }
    }
    cheats::Tick();
    if (has) SpawnNow(r);   // 1 por tick: evita travadas
}

static void Patch(uintptr_t addr, uint8_t value, int count) {
    DWORD old;
    VirtualProtect((void*)addr, count, PAGE_EXECUTE_READWRITE, &old);
    memset((void*)addr, value, count);
    VirtualProtect((void*)addr, count, old, &old);
}

static void InitGame() {
    void* target = (void*)A(0x1403b0840, 0x141fa5a10);
    if (MH_CreateHook(target, (void*)&hkTick, (void**)&oTick) == MH_OK) MH_EnableHook(target);
    Patch(A(0x1403db400, 0x141fd4d0c), 0xFF, 1);
    Patch(A(0x1403db402, 0x141fd4d0e), 0xFF, 1);
    Patch(A(0x1405cd1c5, 0x142203aeb), 0x90, 7);
}

// Steam: o executável só é descompactado depois; espera a chamada certa
using StartupFn = void(WINAPI*)(LPSTARTUPINFOW, uintptr_t);
static StartupFn oStartup;
static void WINAPI hkStartup(LPSTARTUPINFOW si, uintptr_t rdx) {
    static bool done = false;
    const uintptr_t mark = 0x14303978d;
    if (!done && ((uintptr_t)_ReturnAddress() == mark || rdx == mark)) { done = true; InitGame(); }
    oStartup(si, rdx);
}

// ───────────── catálogo ─────────────
enum Cat { ALL, FAV, RECENT, VEHICLE, ROAD, ROADSIDE, WASTE, CONVOY, RACE, OTHER, MELEE, CAT_COUNT };
static const char* kCatName[] = {"Tudo", "Favoritos", "Recentes", "Veículos vazios", "Estrada",
    "Beira da estrada", "Deserto", "Comboios", "Corridas", "Outros", "Armas brancas"};
static const char* kFactions[] = {"Todas", "Buzzards", "Roadkill", "Scrotus", "Gastown"};
struct Entry { std::string path, label, lower; int cat; };
static std::vector<Entry> g_items;
static std::set<std::string> g_fav;
static std::vector<std::string> g_recent;
static std::string g_favFile;

static std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static bool Has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

static void AddEntry(const char* p, int forced = -1) {
    Entry e; e.path = p;
    std::string n = e.path.substr(e.path.rfind('/') + 1);
    for (const char* pre : {"a00_", "a01_", "vehicle_empty_", "encounters_", "en_", "encounter_"})
        if (n.rfind(pre, 0) == 0) n.erase(0, strlen(pre));
    bool up = true;
    for (char& c : n) { if (c == '_') { c = ' '; up = true; } else if (up) { c = (char)toupper((unsigned char)c); up = false; } }
    e.label = n; e.lower = Lower(n + " " + e.path);
    e.cat = Has(e.path, "vehicle_empty") ? VEHICLE : Has(e.path, "convoy") ? CONVOY : Has(e.path, "deathrun") ? RACE
          : (Has(e.path, "roadside") || Has(e.path, "road_side")) ? ROADSIDE : Has(e.path, "/road") ? ROAD
          : Has(e.path, "wasteland") ? WASTE : OTHER;
    if (forced >= 0) e.cat = forced;
    for (auto& x : g_items) if (x.path == e.path) return;
    g_items.push_back(e);
}

static void SaveFav() { std::ofstream f(g_favFile); for (auto& s : g_fav) f << s << '\n'; }
static void LoadCatalog(HMODULE mod) {
    for (auto p : kVehicles) AddEntry(p);
    for (auto p : kAll) AddEntry(p);
    char path[MAX_PATH]; GetModuleFileNameA(mod, path, MAX_PATH);
    g_favFile = std::string(path) + ".favoritos.txt";
    std::ifstream f(g_favFile); std::string line;
    while (std::getline(f, line)) g_fav.insert(line);
    // armas brancas: um caminho de entidade por linha, sem ".ee"
    std::ifstream w(std::string(path) + ".armas.txt");
    while (std::getline(w, line)) {
        while (!line.empty() && isspace((unsigned char)line.back())) line.pop_back();
        if (line.size() > 3 && line.compare(line.size() - 3, 3, ".ee") == 0) line.resize(line.size() - 3);
        if (!line.empty() && line[0] != '#') AddEntry(line.c_str(), MELEE);
    }
}

// ───────────── HUD ─────────────
static float S = 1.0f;   // escala pela resolução
static ImFont* g_big;
static const ImVec4 kAccent(0.96f, 0.52f, 0.13f, 1), kDim(0.60f, 0.57f, 0.53f, 1);

static void Theme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 14; s.ChildRounding = 10; s.FrameRounding = 7; s.GrabRounding = 7; s.ScrollbarRounding = 9;
    s.WindowBorderSize = 1; s.ChildBorderSize = 0; s.ScrollbarSize = 9;
    s.WindowPadding = {18, 16}; s.FramePadding = {11, 8}; s.ItemSpacing = {10, 8};
    s.SelectableTextAlign = {0, 0.5f};
    auto c = s.Colors;
    c[ImGuiCol_WindowBg] = {0.055f, 0.050f, 0.047f, 0.96f};
    c[ImGuiCol_ChildBg] = {0.095f, 0.087f, 0.080f, 1};
    c[ImGuiCol_Border] = {0.96f, 0.52f, 0.13f, 0.30f};
    c[ImGuiCol_Text] = {0.94f, 0.91f, 0.86f, 1};
    c[ImGuiCol_TextDisabled] = kDim;
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Button] = {0.16f, 0.14f, 0.125f, 1};
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_ButtonHovered] = {0.26f, 0.19f, 0.13f, 1};
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_ButtonActive] = {0.45f, 0.26f, 0.10f, 1};
    c[ImGuiCol_Header] = {0.96f, 0.52f, 0.13f, 0.22f};
    c[ImGuiCol_HeaderHovered] = {0.96f, 0.52f, 0.13f, 0.14f};
    c[ImGuiCol_HeaderActive] = {0.96f, 0.52f, 0.13f, 0.35f};
    c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    s.ScaleAllSizes(S);
}

// ───────────── estado compartilhado entre os dois modos ─────────────
static int g_tab = 0;                   // aba do modo expandido (0 spawner, 1 trainer)
static int qty = 1;
static float dist = 8.0f, height = 0.2f, side = 0.0f, toastUntil = 0;
static std::string toast;

static void Enqueue(const Entry& t) {
    {
        std::lock_guard<std::mutex> l(g_lock);
        for (int k = 0; k < qty; k++) g_queue.push_back({t.path, dist, height, side + k * 4.0f});
    }
    g_recent.erase(std::remove(g_recent.begin(), g_recent.end(), t.path), g_recent.end());
    g_recent.insert(g_recent.begin(), t.path);
    if (g_recent.size() > 15) g_recent.pop_back();
    toast = "Criando " + std::to_string(qty) + "x " + t.label;
    toastUntil = (float)ImGui::GetTime() + 2.5f;
}

static void DrawToast() {
    if (ImGui::GetTime() >= toastUntil) return;
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos({io.DisplaySize.x * 0.5f, io.DisplaySize.y - 60 * S}, 0, {0.5f, 1});
    ImGui::Begin("##toast", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextColored(kAccent, "%s", toast.c_str());
    ImGui::End();
}

static bool InCat(const Entry& e, int c) {
    return c == ALL || e.cat == c || (c == FAV && g_fav.count(e.path)) ||
           (c == RECENT && std::find(g_recent.begin(), g_recent.end(), e.path) != g_recent.end());
}

// ───────────── modo compacto: lista vertical, navegação por teclado ─────────────
static int g_view = 0, g_row = 0, g_cat = ALL, g_csel = 0, g_tsel = 0;
static const char* g_ctitle = "";

static void DrawCompact() {
    struct Row { const char* label; int cat; const char* hint; };
    static const Row rows[] = {
        {"Todos os itens", -1, "Lista completa de entidades."},
        {"Favoritos", FAV, "Seus itens marcados."},
        {"Recentes", RECENT, "Os últimos que você criou."},
        {"Veículos vazios", VEHICLE, "Carros sem motorista, prontos para usar."},
        {"Estrada", ROAD, "Encontros de estrada."},
        {"Beira da estrada", ROADSIDE, "Acampamentos e pontos de beira de estrada."},
        {"Deserto", WASTE, "Encontros do deserto aberto."},
        {"Comboios", CONVOY, "Comboios e escoltas."},
        {"Corridas", RACE, "Death runs e corridas."},
        {"Outros", OTHER, "Todo o resto."},
        {"Armas brancas", MELEE, "Lista em mm_spawner.asi.armas.txt."},
        {"Trainer", -2, "Vida, munição, teleporte e mais."},
        {"Modo expandido", -3, "Painel completo com filtros e controles."}};
    const int N = IM_ARRAYSIZE(rows);
    ImGuiIO& io = ImGui::GetIO();
    auto K = [](ImGuiKey k, bool rep = false) { return ImGui::IsKeyPressed(k, rep); };
    // teclado numérico (NumLock ligado): 8 sobe, 2 desce, 4/6 quantidade, 5 ou Enter confirma, 0 volta, 9/3 pula página
    const bool enter = K(ImGuiKey_Keypad5) || K(ImGuiKey_Enter) || K(ImGuiKey_KeypadEnter);
    const bool up = K(ImGuiKey_Keypad8, true), down = K(ImGuiKey_Keypad2, true);
    const bool back = K(ImGuiKey_Keypad0) || K(ImGuiKey_KeypadDecimal);
    if (K(ImGuiKey_KeypadAdd)) { g_compact = false; return; }

    ImGui::SetNextWindowSize({380 * S, 690 * S});
    ImGui::SetNextWindowPos({40 * S, io.DisplaySize.y * 0.5f}, ImGuiCond_Always, {0, 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("##compact", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    const ImVec2 p = ImGui::GetWindowPos();
    const float w = ImGui::GetWindowWidth(), H = ImGui::GetWindowHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 orange = ImGui::GetColorU32(kAccent), light = IM_COL32(255, 179, 71, 255);
    const ImU32 dark = IM_COL32(20, 16, 12, 255), rust = IM_COL32(150, 64, 20, 255), text = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 dim = ImGui::GetColorU32(kDim);
    const float top = 100 * S, rowH = 38 * S, foot = 92 * S;

    for (float x = -20 * S; x < w; x += 28 * S)   // faixa de perigo
        dl->AddQuadFilled({p.x + x, p.y + 10 * S}, {p.x + x + 14 * S, p.y + 10 * S}, {p.x + x + 24 * S, p.y}, {p.x + x + 10 * S, p.y}, orange);
    dl->AddRectFilledMultiColor({p.x, p.y + 10 * S}, {p.x + w, p.y + 92 * S}, rust, orange, orange, rust);
    ImGui::SetCursorPos({18 * S, 20 * S});
    ImGui::PushFont(g_big); ImGui::PushStyleColor(ImGuiCol_Text, dark);
    ImGui::TextUnformatted("WASTELAND SPAWNER");
    ImGui::PopFont();
    ImGui::SetCursorPos({18 * S, 60 * S});
    ImGui::TextUnformatted(g_view == 0 ? "MENU PRINCIPAL" : g_ctitle);
    ImGui::PopStyleColor();
    if (g_view == 0) {
        char b[16]; snprintf(b, sizeof b, "%d/%d", g_row + 1, N);
        dl->AddText({p.x + w - ImGui::CalcTextSize(b).x - 18 * S, p.y + 62 * S}, dark, b);
    }

    const char* desc = "";
    if (g_view == 0) {
        if (up) g_row = (g_row + N - 1) % N;
        if (down) g_row = (g_row + 1) % N;
        desc = rows[g_row].hint;
        if (back) g_open = false;
        ImGui::SetCursorPos({0, top});
        for (int i = 0; i < N; i++) {
            ImGui::PushID(i);
            const ImVec2 q = ImGui::GetCursorScreenPos();
            ImGui::Dummy({w, rowH});
            const bool sel = g_row == i;
            if (sel) dl->AddRectFilledMultiColor(q, {q.x + w, q.y + rowH}, orange, light, light, orange);
            const ImU32 tc = sel ? dark : text;
            const float cy = q.y + rowH * 0.5f;
            dl->AddQuadFilled({q.x + 22 * S, cy - 5 * S}, {q.x + 27 * S, cy}, {q.x + 22 * S, cy + 5 * S}, {q.x + 17 * S, cy}, tc);
            dl->AddText({q.x + 40 * S, q.y + 9 * S}, tc, rows[i].label);
            if (rows[i].cat >= -1) {
                int n = 0;
                for (auto& e : g_items) n += InCat(e, rows[i].cat < 0 ? ALL : rows[i].cat);
                char b[16]; snprintf(b, sizeof b, "%d", n);
                dl->AddText({q.x + w - ImGui::CalcTextSize(b).x - 18 * S, q.y + 9 * S}, sel ? dark : dim, b);
            }
            if (enter && sel) {
                const Row& r = rows[i];
                if (r.cat == -2) { g_view = 2; g_tsel = 0; g_ctitle = "TRAINER"; }
                else if (r.cat == -3) { g_compact = false; g_tab = 0; }
                else { g_view = 1; g_cat = r.cat < 0 ? ALL : r.cat; g_ctitle = r.label; g_csel = 0; }
            }
            ImGui::PopID();
        }
    } else if (g_view == 2) {   // trainer compacto
        const int prev = g_tsel;
        if (up) g_tsel--;
        if (down) g_tsel++;
        g_tsel = std::max(0, std::min(g_tsel, cheats::CompactCount() - 1));
        if (K(ImGuiKey_Keypad4, true)) cheats::CompactAdjust(g_tsel, -1);
        if (K(ImGuiKey_Keypad6, true)) cheats::CompactAdjust(g_tsel, +1);
        if (K(ImGuiKey_Keypad9)) cheats::CompactMax(g_tsel);
        if (enter) cheats::CompactActivate(g_tsel);
        if (back) g_view = 0;
        ImGui::SetCursorPos({0, top});
        ImGui::BeginChild("##ct", {w, H - top - foot}, 0, ImGuiWindowFlags_NoBackground);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        const float rw = ImGui::GetContentRegionAvail().x;
        const int cnt = cheats::CompactCount();
        ImGuiListClipper clip; clip.Begin(cnt, rowH);
        while (clip.Step())
            for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
                cheats::CRow cr = cheats::CompactRow(r);
                ImGui::PushID(r);
                const ImVec2 q = ImGui::GetCursorScreenPos();
                ImGui::Dummy({rw, rowH});
                const bool sel = r == g_tsel;
                if (sel) {
                    dl->AddRectFilledMultiColor(q, {q.x + rw, q.y + rowH}, orange, light, light, orange);
                    if (g_tsel != prev) ImGui::SetScrollHereY();
                }
                const ImU32 tc = sel ? dark : text;
                if (cr.locked) dl->AddCircleFilled({q.x + 9 * S, q.y + rowH * 0.5f}, 3.5f * S, sel ? dark : orange);
                dl->AddText({q.x + 20 * S, q.y + 9 * S}, tc, cr.label);
                dl->AddText({q.x + rw - ImGui::CalcTextSize(cr.value).x - 16 * S, q.y + 9 * S}, sel ? dark : orange, cr.value);
                ImGui::PopID();
            }
        ImGui::PopStyleVar();
        ImGui::EndChild();
        static char tb[256];
        snprintf(tb, sizeof tb, "%s\n%s", cheats::CompactHint(g_tsel), cheats::g_status.c_str());
        desc = tb;
    } else {
        std::vector<int> v;
        for (int i = 0; i < (int)g_items.size(); i++)
            if (InCat(g_items[i], g_cat)) v.push_back(i);
        const int n = (int)v.size();
        const int prev = g_csel;
        if (up) g_csel--;
        if (down) g_csel++;
        if (K(ImGuiKey_Keypad9, true)) g_csel -= 8;
        if (K(ImGuiKey_Keypad3, true)) g_csel += 8;
        g_csel = std::max(0, std::min(g_csel, n - 1));
        if (K(ImGuiKey_Keypad4, true)) qty = std::max(1, qty - 1);
        if (K(ImGuiKey_Keypad6, true)) qty = std::min(10, qty + 1);
        if (back) g_view = 0;
        bool spawn = enter;
        ImGui::SetCursorPos({0, top});
        ImGui::BeginChild("##cl", {w, H - top - foot}, 0, ImGuiWindowFlags_NoBackground);
        if (n == 0) ImGui::TextColored(kDim, "  Nada encontrado.");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        const float rw = ImGui::GetContentRegionAvail().x;
        ImGuiListClipper clip; clip.Begin(n, rowH);
        while (clip.Step())
            for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
                const Entry& e = g_items[v[r]];
                ImGui::PushID(r);
                const ImVec2 q = ImGui::GetCursorScreenPos();
                ImGui::Dummy({rw, rowH});
                const bool sel = r == g_csel;
                if (sel) {
                    dl->AddRectFilledMultiColor(q, {q.x + rw, q.y + rowH}, orange, light, light, orange);
                    if (g_csel != prev) ImGui::SetScrollHereY();
                }
                dl->AddText({q.x + 16 * S, q.y + 9 * S}, sel ? dark : text, e.label.c_str());
                if (g_fav.count(e.path)) dl->AddCircleFilled({q.x + rw - 16 * S, q.y + rowH * 0.5f}, 4 * S, sel ? dark : orange);
                ImGui::PopID();
            }
        ImGui::PopStyleVar();
        ImGui::EndChild();
        if (spawn && n) Enqueue(g_items[v[g_csel]]);
        static char b[64]; snprintf(b, sizeof b, "Quantidade: %d   Distância: %.0f m", qty, dist);
        desc = b;
    }
    dl->AddLine({p.x + 14 * S, p.y + H - foot}, {p.x + w - 14 * S, p.y + H - foot}, IM_COL32(90, 70, 48, 255));
    ImGui::SetCursorPos({16 * S, H - foot + 10 * S});
    ImGui::PushTextWrapPos(w - 16 * S); ImGui::TextColored(kDim, "%s", desc); ImGui::PopTextWrapPos();
    ImGui::SetWindowFontScale(0.85f);
    ImGui::SetCursorPos({16 * S, H - 32 * S});
    ImGui::TextColored(kAccent, "%s", g_view == 2 ? "8/2 mover   4/6 valor   5 ação   0 voltar" : g_view ? "8/2 mover   5 criar   4/6 qtd   0 voltar" : "8/2 mover   5 abrir   0 fechar   + expandir");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::End();
}

static void DrawFull() {
    static int cat = ALL, faction = 0, sel = 0;
    static char search[128] = "";
    ImGuiIO& io = ImGui::GetIO();

    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, io.DisplaySize, IM_COL32(0, 0, 0, 110));
    ImGui::SetNextWindowSize({1040 * S, 640 * S});
    ImGui::SetNextWindowPos({io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f}, ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::Begin("##spawner", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);

    ImGui::PushFont(g_big); ImGui::TextColored(kAccent, "WASTELAND SPAWNER"); ImGui::PopFont();
    ImGui::SameLine(ImGui::GetContentRegionMax().x - 420 * S);
    ImGui::TextDisabled("Enter: criar   •   duplo clique: criar   •   Esc: fechar");
    int& tab = g_tab;
    for (int i = 0; i < 2; i++) {
        if (i) ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, tab == i ? ImVec4(0.45f, 0.26f, 0.10f, 1) : ImGui::GetStyle().Colors[ImGuiCol_Button]);
        if (ImGui::Button(i ? "TRAINER" : "SPAWNER", {150 * S, 0})) tab = i;
        ImGui::PopStyleColor();
    }
    ImGui::SameLine(); if (ImGui::Button("COMPACTO  [Tab]", {170 * S, 0})) g_compact = true;
    if (tab == 1) { cheats::DrawTab(S, kAccent, kDim); ImGui::End(); return; }
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", "Buscar veículo, encontro, facção...", search, sizeof(search));

    const float h = ImGui::GetContentRegionAvail().y;
    const auto pad = ImGuiChildFlags_AlwaysUseWindowPadding;

    ImGui::BeginChild("cats", {200 * S, h}, pad);
    for (int i = 0; i < CAT_COUNT; i++)
        if (ImGui::Selectable(kCatName[i], cat == i, 0, {0, 30 * S})) cat = i;
    ImGui::Spacing(); ImGui::TextDisabled("FACÇÃO");
    ImGui::SetNextItemWidth(-1);
    ImGui::Combo("##faction", &faction, kFactions, IM_ARRAYSIZE(kFactions));
    ImGui::EndChild();
    ImGui::SameLine();

    std::string term = Lower(search), fac = Lower(kFactions[faction]);
    std::vector<int> view;
    for (int i = 0; i < (int)g_items.size(); i++) {
        const Entry& e = g_items[i];
        bool ok = cat == ALL || e.cat == cat
            || (cat == FAV && g_fav.count(e.path))
            || (cat == RECENT && std::find(g_recent.begin(), g_recent.end(), e.path) != g_recent.end());
        if (ok && faction) ok = Has(e.lower, fac.c_str());
        if (ok && !term.empty()) ok = Has(e.lower, term.c_str());
        if (ok) view.push_back(i);
    }
    if (!view.empty() && std::find(view.begin(), view.end(), sel) == view.end()) sel = view[0];

    bool spawn = false;
    ImGui::BeginChild("list", {500 * S, h}, pad);
    ImGui::TextDisabled("%d resultados", (int)view.size());
    ImGuiListClipper clip; clip.Begin((int)view.size());
    while (clip.Step())
        for (int row = clip.DisplayStart; row < clip.DisplayEnd; row++) {
            int i = view[row]; const Entry& e = g_items[i];
            ImGui::PushID(i);
            if (ImGui::Selectable("##row", sel == i, ImGuiSelectableFlags_AllowDoubleClick, {0, 44 * S})) {
                sel = i; if (ImGui::IsMouseDoubleClicked(0)) spawn = true;
            }
            ImVec2 p = ImGui::GetItemRectMin();
            auto dl = ImGui::GetWindowDrawList();
            if (sel == i) dl->AddRectFilled(p, {p.x + 3 * S, p.y + 44 * S}, ImGui::GetColorU32(kAccent));
            dl->AddText({p.x + 12 * S, p.y + 4 * S}, ImGui::GetColorU32(ImGuiCol_Text), e.label.c_str());
            dl->AddText({p.x + 12 * S, p.y + 23 * S}, ImGui::GetColorU32(kDim), kCatName[e.cat]);
            if (g_fav.count(e.path))
                dl->AddCircleFilled({p.x + ImGui::GetItemRectSize().x - 14 * S, p.y + 22 * S}, 4 * S, ImGui::GetColorU32(kAccent));
            ImGui::PopID();
        }
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("details", {0, h}, pad);
    if (!view.empty()) {
        const Entry& e = g_items[sel];
        ImGui::PushFont(g_big); ImGui::TextWrapped("%s", e.label.c_str()); ImGui::PopFont();
        ImGui::TextColored(kAccent, "%s", kCatName[e.cat]);
        ImGui::PushStyleColor(ImGuiCol_Text, kDim);
        ImGui::TextWrapped("%s", e.path.c_str());
        ImGui::PopStyleColor();
        bool fav = g_fav.count(e.path) > 0;
        if (ImGui::Button(fav ? "Remover dos favoritos" : "Adicionar aos favoritos", {-1, 0})) {
            if (fav) g_fav.erase(e.path); else g_fav.insert(e.path);
            SaveFav();
        }
        ImGui::Separator();
        ImGui::PushItemWidth(-1);
        ImGui::TextDisabled("Distância à frente"); ImGui::SliderFloat("##d", &dist, 3, 60, "%.0f m");
        ImGui::TextDisabled("Altura"); ImGui::SliderFloat("##h", &height, 0, 15, "%.1f m");
        ImGui::TextDisabled("Deslocamento lateral"); ImGui::SliderFloat("##s", &side, -20, 20, "%.0f m");
        ImGui::TextDisabled("Quantidade"); ImGui::SliderInt("##q", &qty, 1, 10);
        ImGui::PopItemWidth();
        ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - 68 * S));
        ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.05f, 0.02f, 1));
        ImGui::PushFont(g_big);
        spawn |= ImGui::Button("CRIAR", {-1, 50 * S});
        ImGui::PopFont(); ImGui::PopStyleColor(2);
        spawn |= ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
        if (spawn) {
            Enqueue(g_items[sel]);
        }
    } else if (cat == MELEE) ImGui::TextWrapped("Adicione os caminhos das armas em mm_spawner.asi.armas.txt (pasta scripts) e reinicie o jogo.");
    else ImGui::TextDisabled("Nada encontrado.");
    ImGui::EndChild();
    ImGui::End();

}

static void Draw() {
    if (!g_compact && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) g_compact = true;   // Tab só no expandido (no compacto o Tab é do jogo)
    if (g_compact) DrawCompact(); else DrawFull();
    DrawToast();
}

// ───────────── DirectX 11 / janela ─────────────
using PresentFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT);
using ResizeFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
static PresentFn oPresent;
static ResizeFn oResize;
static ID3D11Device* g_dev; static ID3D11DeviceContext* g_ctx; static ID3D11RenderTargetView* g_rtv;
static WNDPROC oWndProc;

static LRESULT CALLBACK hkWndProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if ((m == WM_KEYDOWN) && !(lp & (1 << 30))) {
        bool typing = g_open && !g_compact && ImGui::GetIO().WantTextInput;
        // "/" (US), "/" (ABNT2 = 0xC1), "/" do numérico ou F8
        bool key = wp == VK_F8 || (!typing && (wp == VK_OEM_2 || wp == 0xC1 || wp == VK_DIVIDE));
        // Esc fecha só no modo expandido; no compacto ele continua sendo o pause do jogo
        if (key || (g_open && !g_compact && wp == VK_ESCAPE)) {
            bool was = g_open; g_open = !g_open && key;
            if (g_open && !was) { g_compact = true; g_view = 0; }
            return 0;
        }
    }
    if ((!g_open || g_compact) && m == WM_KEYDOWN && !(lp & (1 << 30))) cheats::OnHotkey(wp);
    if (g_open && !g_compact) {   // expandido: o menu captura teclado e mouse
        ImGui_ImplWin32_WndProcHandler(w, m, wp, lp);
        if ((m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || (m >= WM_KEYFIRST && m <= WM_KEYLAST) || m == WM_INPUT)
            return DefWindowProcW(w, m, wp, lp);
    } else if (g_open && (m == WM_KEYDOWN || m == WM_KEYUP)) {   // compacto: só o teclado numérico (e Enter)
        if (wp >= VK_NUMPAD0 && wp <= VK_DECIMAL) { ImGui_ImplWin32_WndProcHandler(w, m, wp, lp); return 0; }
        if (wp == VK_RETURN) ImGui_ImplWin32_WndProcHandler(w, m, wp, lp);   // o jogo também recebe
    }
    return CallWindowProcW(oWndProc, w, m, wp, lp);
}

static HRESULT WINAPI hkPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
    static bool ready = false;
    if (!ready && SUCCEEDED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev))) {
        g_dev->GetImmediateContext(&g_ctx);
        DXGI_SWAP_CHAIN_DESC d; sc->GetDesc(&d);
        S = std::max(0.8f, d.BufferDesc.Height / 1080.0f);
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr;
        const char* font = "C:\\Windows\\Fonts\\segoeui.ttf";
        if (GetFileAttributesA(font) != INVALID_FILE_ATTRIBUTES) {
            static const ImWchar gl[] = {0x20, 0xFF, 0x2022, 0x2022, 0x2026, 0x2026, 0x2190, 0x2193, 0};
            io.Fonts->AddFontFromFileTTF(font, 18 * S, nullptr, gl);
            g_big = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 26 * S, nullptr, gl);
        }
        Theme();
        ImGui_ImplWin32_Init(d.OutputWindow);
        ImGui_ImplDX11_Init(g_dev, g_ctx);
        oWndProc = (WNDPROC)SetWindowLongPtrW(d.OutputWindow, GWLP_WNDPROC, (LONG_PTR)hkWndProc);
        ready = true;
    }
    if (ready) {
        if (!g_rtv) {
            ID3D11Texture2D* bb = nullptr;
            if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb))) {
                g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv); bb->Release();
            }
        }
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame();
        ImGui::GetIO().MouseDrawCursor = g_open && !g_compact;
        ImGui::NewFrame();
        if (g_open) Draw();
        ImGui::Render();
        ID3D11RenderTargetView* old = nullptr; ID3D11DepthStencilView* ds = nullptr;
        g_ctx->OMGetRenderTargets(1, &old, &ds);
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_ctx->OMSetRenderTargets(1, &old, ds);
        if (old) old->Release();
        if (ds) ds->Release();
    }
    return oPresent(sc, sync, flags);
}

static HRESULT WINAPI hkResize(IDXGISwapChain* sc, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl) {
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
    return oResize(sc, n, w, h, f, fl);
}

static DWORD WINAPI HookD3D(LPVOID) {
    Sleep(3000);
    HWND w = CreateWindowExA(0, "STATIC", "", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, 0, 0, 0, 0);
    DXGI_SWAP_CHAIN_DESC d = {};
    d.BufferCount = 1; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.OutputWindow = w; d.SampleDesc.Count = 1; d.Windowed = TRUE;
    IDXGISwapChain* sc; ID3D11Device* dev; ID3D11DeviceContext* ctx;
    if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &d, &sc, &dev, nullptr, &ctx))) {
        void** vt = *reinterpret_cast<void***>(sc);
        void* present = vt[8]; void* resize = vt[13];
        sc->Release(); dev->Release(); ctx->Release();
        MH_CreateHook(present, (void*)&hkPresent, (void**)&oPresent);
        MH_CreateHook(resize, (void*)&hkResize, (void**)&oResize);
        MH_EnableHook(present); MH_EnableHook(resize);
    }
    DestroyWindow(w);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE mod, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(mod);
    LoadCatalog(mod);
    MH_Initialize();
    g_gog = *reinterpret_cast<uint64_t*>(0x14192a150) == 0x1c3c00001bf0ULL;
    if (g_gog) InitGame();
    else {
        void* f = (void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetStartupInfoW");
        MH_CreateHook(f, (void*)&hkStartup, (void**)&oStartup);
        MH_EnableHook(f);
    }
    CloseHandle(CreateThread(nullptr, 0, HookD3D, nullptr, 0, nullptr));
    return TRUE;
}
