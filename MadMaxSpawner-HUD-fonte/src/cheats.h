// Trainer: funções da tabela MadMax_v4_51 (Paul44 & cia) reimplementadas como ganchos AOB nativos.
#pragma once
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace cheats {

enum Slot { S_HEALTH, S_GOD, S_SCRAP, S_CANTEEN, S_AMMO, S_FURY, S_FURYOFF, S_LEGEND, S_CAR, S_FUEL,
            S_BOOST, S_SNIPER, S_COORD, S_WAYPT, S_MAPICON, S_WTIME, S_COUNT };

static uint8_t* g_blk = nullptr;
static bool g_on = false;
static std::string g_status;
static std::vector<std::string> g_fail;
static int g_hooksOk = 0;

static uintptr_t SL(int i) { return (uintptr_t)g_blk + i * 8; }
static uintptr_t Get(int i) { return g_blk ? *(volatile uintptr_t*)SL(i) : 0; }

// ── leitura/escrita segura ──
static bool RdMem(uintptr_t a, void* o, size_t n) {
    __try { memcpy(o, (void*)a, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool WrMem(uintptr_t a, const void* i, size_t n) {
    __try { memcpy((void*)a, i, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
template <class T> static bool Rd(uintptr_t a, T& o) { return a && RdMem(a, &o, sizeof(T)); }
template <class T> static bool Wr(uintptr_t a, T v) { return a && WrMem(a, &v, sizeof(T)); }
static uintptr_t Chain(uintptr_t p, const uintptr_t* offs, int n) {
    for (int i = 0; i < n; i++) { uintptr_t q = 0; if (!p || !Rd(p + offs[i], q)) return 0; p = q; }
    return p;
}

// ── endereços dos valores ──
static uintptr_t Plus(uintptr_t p, uintptr_t o) { return p ? p + o : 0; }
static uintptr_t CoordBase() {
    const uintptr_t o[] = {0x460, 0xB0, 0x30, 0x1D8, 0x1C0};
    return Plus(Chain(Get(S_COORD), o, 5), 0x150);
}
static uintptr_t CarHp() {
    const uintptr_t o[] = {0xBE0, 0x298, 0x128};
    return Plus(Chain(Get(S_CAR), o, 3), 0x2A0);
}
static uintptr_t WorldTime() {
    uintptr_t g = Get(S_WTIME), p = 0;
    return (g && Rd(g, p)) ? Plus(p, 0x28) : 0;
}
static uintptr_t FuryAddr() { uintptr_t p = Get(S_FURY); return p ? p + (uint32_t)Get(S_FURYOFF) : 0; }

// ── localizador de padrões ──
static void ModuleRange(uintptr_t& b, size_t& n) {
    b = (uintptr_t)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    n = nt->OptionalHeader.SizeOfImage;
}
static uintptr_t Scan(const char* pat) {
    std::vector<int> p;
    for (const char* s = pat; *s;) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (*s == '?' || *s == '*') { p.push_back(-1); while (*s && *s != ' ') s++; }
        else { p.push_back((int)strtol(s, nullptr, 16)); while (*s && *s != ' ') s++; }
    }
    uintptr_t b; size_t n; ModuleRange(b, n);
    for (uintptr_t a = b; a < b + n;) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void*)a, &mbi, sizeof(mbi))) break;
        uintptr_t end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        bool code = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                    (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
        if (code && end - a >= p.size()) {
            auto m = (const uint8_t*)a;
            for (size_t i = 0, last = end - a - p.size(); i <= last; i++) {
                size_t k = 0;
                while (k < p.size() && (p[k] < 0 || m[i + k] == p[k])) k++;
                if (k == p.size()) return a + i;
            }
        }
        a = end;
    }
    return 0;
}

// ── emissor de código x64 ──
struct Em {
    uintptr_t base; std::vector<uint8_t> v;
    uintptr_t here() const { return base + v.size(); }
    void raw(std::initializer_list<int> b) { for (int x : b) v.push_back((uint8_t)x); }
    void bytes(const uint8_t* p, int n) { v.insert(v.end(), p, p + n); }
    void imm32(uint32_t x) { for (int i = 0; i < 4; i++) v.push_back((x >> (8 * i)) & 0xFF); }
    void disp(uintptr_t t, int trailing = 0) { imm32((uint32_t)(int32_t)((intptr_t)t - (intptr_t)(here() + 4 + trailing))); }
    void store(int reg, uintptr_t slot, bool q = true) {   // mov [rip+slot], reg
        int rex = 0x40 | (q ? 8 : 0) | (reg >= 8 ? 4 : 0);
        if (rex != 0x40) v.push_back((uint8_t)rex);
        v.push_back(0x89); v.push_back((uint8_t)(((reg & 7) << 3) | 5)); disp(slot);
    }
    size_t jcc(int op) { v.push_back((uint8_t)op); v.push_back(0); return v.size() - 1; }
    void fix(size_t i) { v[i] = (uint8_t)(v.size() - (i + 1)); }
};

struct HookDef { const char* name; const char* pat; int off; int len; std::function<void(Em&)> pre; };
struct Inst { uintptr_t addr; int len; uint8_t orig[16]; };
static std::vector<Inst> g_inst;
static size_t g_codeOff = 0x400;

static uint8_t* AllocNear() {
    uintptr_t b; size_t n; ModuleRange(b, n);
    for (uintptr_t off = 0x10000; off < 0x40000000; off += 0x10000) {
        uintptr_t t[2] = {b + n + off, b - off};
        for (uintptr_t a : t) {
            void* p = VirtualAlloc((void*)a, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (p) return (uint8_t*)p;
        }
    }
    return nullptr;
}

static bool Install(const HookDef& h) {
    uintptr_t m = Scan(h.pat);
    if (!m) { g_fail.push_back(h.name); return false; }
    uintptr_t at = m + h.off;
    Inst in{at, h.len, {}};
    memcpy(in.orig, (void*)at, h.len);
    g_codeOff = (g_codeOff + 15) & ~(size_t)15;
    uintptr_t cave = (uintptr_t)g_blk + g_codeOff;
    Em e{cave, {}};
    h.pre(e);
    e.bytes(in.orig, h.len);
    e.raw({0xE9}); e.imm32((uint32_t)(int32_t)((intptr_t)(at + h.len) - (intptr_t)(e.here() + 4)));
    if (g_codeOff + e.v.size() > 0x10000) { g_fail.push_back(h.name); return false; }
    memcpy((void*)cave, e.v.data(), e.v.size());
    g_codeOff += e.v.size();
    DWORD old;
    VirtualProtect((void*)at, h.len, PAGE_EXECUTE_READWRITE, &old);
    *(uint8_t*)at = 0xE9;
    *(int32_t*)(at + 1) = (int32_t)((intptr_t)cave - (intptr_t)(at + 5));
    for (int i = 5; i < h.len; i++) *(uint8_t*)(at + i) = 0x90;
    VirtualProtect((void*)at, h.len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, h.len);
    g_inst.push_back(in);
    return true;
}

static void Disable() {
    for (auto& i : g_inst) {
        DWORD old;
        VirtualProtect((void*)i.addr, i.len, PAGE_EXECUTE_READWRITE, &old);
        memcpy((void*)i.addr, i.orig, i.len);
        VirtualProtect((void*)i.addr, i.len, old, &old);
        FlushInstructionCache(GetCurrentProcess(), (void*)i.addr, i.len);
    }
    g_inst.clear(); g_on = false; g_status = "Cheats desativados.";
    if (g_blk) memset(g_blk, 0, 0x200);
}

static void Enable() {
    if (g_on) return;
    if (!g_blk) { g_blk = AllocNear(); g_codeOff = 0x400; }
    if (!g_blk) { g_status = "Falha ao reservar memória."; return; }
    g_fail.clear(); g_hooksOk = 0;
    const HookDef defs[] = {
        {"vida",       "8B 41 1C 89 47 FC", 0, 6, [](Em& e) { e.store(1, SL(S_HEALTH)); }},
        {"godmode",    "41 88 83 E9 00 00 00", 0, 7, [](Em& e) {
            e.raw({0x80, 0x3D}); e.disp(SL(S_GOD), 1); e.raw({0}); size_t j = e.jcc(0x74); e.raw({0xB0, 1}); e.fix(j); }},
        {"sucata",     "F3 42 0F 10 44 FF 0C", 0, 7, [](Em& e) {
            e.raw({0x49, 0x81, 0xFF}); e.imm32(0x11D0); size_t j = e.jcc(0x75);
            e.raw({0x50, 0x4A, 0x8D, 0x04, 0xFF}); e.store(0, SL(S_SCRAP)); e.raw({0x58}); e.fix(j); }},
        {"cantil",     "F3 0F 10 41 0C 48 8B", 0, 5, [](Em& e) {
            e.raw({0x48, 0x83, 0xFF, 0x48}); size_t j = e.jcc(0x75); e.store(1, SL(S_CANTEEN)); e.fix(j); }},
        {"municao",    "C3 0F B7 40 04 C3", 1, 5, [](Em& e) {
            e.raw({0x81, 0x38}); e.imm32(0xA83A99C8); size_t j = e.jcc(0x75); e.store(0, SL(S_AMMO)); e.fix(j); }},
        {"furia",      "F3 0F 10 0C 18 48", 0, 5, [](Em& e) {
            e.raw({0x49, 0x83, 0xFC, 0x5F}); size_t j = e.jcc(0x75);
            e.store(3, SL(S_FURY)); e.store(0, SL(S_FURYOFF), false); e.fix(j); }},
        {"lenda",      "8B 80 30 01 00 00 41", 0, 6, [](Em& e) { e.store(0, SL(S_LEGEND)); }},
        {"carro",      "48 8B 06 48 8D 55 80", 0, 7, [](Em& e) { e.store(6, SL(S_CAR)); }},
        {"combustivel","F3 0F 11 43 0C 76", 0, 5, [](Em& e) { e.store(3, SL(S_FUEL)); }},
        {"boost",      "0F 29 74 24 20 48 8B 3B", 0, 5, [](Em& e) {
            e.raw({0x81, 0x79, 0x38}); e.imm32(0x8D5613DD); size_t j = e.jcc(0x75); e.store(1, SL(S_BOOST)); e.fix(j); }},
        {"sniper",     "F3 0F 2C 88 C8 02 00 00 41 89 8C 24 18 09 00 00 48 85 DB 74 2A", 0, 8, [](Em& e) { e.store(6, SL(S_SNIPER)); }},
        {"coordenadas","48 8B 01 FF 50 20 48 ?? ?? 48 ?? ?? E8", 0, 6, [](Em& e) { e.store(1, SL(S_COORD)); }},
        {"waypoint",   "89 41 E4 8B 42 08 48 83 C2 20 89 41 E8 8B 42 EC 89", 0, 6, [](Em& e) { e.store(1, SL(S_WAYPT)); }},
        {"icone-mapa", "F3 0F 10 80 08 02 00 00 F3 0F 10 88 0C 02 00 00 4C", 0, 8, [](Em& e) { e.store(0, SL(S_MAPICON)); }},
    };
    for (auto& d : defs) if (Install(d)) g_hooksOk++;
    uintptr_t m = Scan("48 89 5C 24 58 48 89 7C 24 40");
    int32_t rel = 0;
    if (m && Rd(m - 4, rel)) { *(uintptr_t*)SL(S_WTIME) = m + rel; g_hooksOk++; } else g_fail.push_back("hora");
    g_on = true;
    g_status = "Ativo: " + std::to_string(g_hooksOk) + "/14 ganchos.";
    if (!g_fail.empty()) { g_status += " Não achei:"; for (auto& f : g_fail) g_status += " " + f; }
}

// ── campos editáveis ──
enum VT { VF, VI, VW };
struct Field {
    const char* grp; const char* name; std::function<uintptr_t()> addr; VT t;
    float speed; float maxBtn; bool lock = false; float fv = 0; int iv = 0;
};
static std::vector<Field>& Fields() {
    static std::vector<Field> f = {
        {"JOGADOR", "Vida", [] { return Plus(Get(S_HEALTH), 0x1C); }, VF, 1, -1},
        {"JOGADOR", "Sucata", [] { return Plus(Get(S_SCRAP), 0x0C); }, VF, 10, -1},
        {"JOGADOR", "Água (cantil)", [] { return Plus(Get(S_CANTEEN), 0x0C); }, VF, 0.5f, -1},
        {"JOGADOR", "Fúria", [] { return FuryAddr(); }, VF, 5, 750},
        {"JOGADOR", "Munição shotgun", [] { return Plus(Get(S_AMMO), 0x04); }, VW, 1, -1},
        {"JOGADOR", "Munição thunderpoon", [] { return Plus(Get(S_AMMO), 0x0C); }, VW, 1, -1},
        {"JOGADOR", "Nível de lenda", [] { return Plus(Get(S_LEGEND), 0x130); }, VI, 1, -1},
        {"JOGADOR", "Griffa", [] { return Plus(Get(S_LEGEND), 0x128); }, VI, 1, -1},
        {"CARRO", "Vida do carro", [] { return CarHp(); }, VF, 1, 100},
        {"CARRO", "Combustível", [] { return Plus(Get(S_FUEL), 0x0C); }, VF, 1, -1},
        {"CARRO", "Boost", [] { return Get(S_BOOST); }, VF, 0.5f, -1},
        {"CARRO", "Munição sniper", [] { return Plus(Get(S_SNIPER), 0x370); }, VI, 1, -1},
        {"MUNDO", "Hora do dia", [] { return WorldTime(); }, VF, 0.05f, -1},
        {"POSIÇÃO", "X", [] { return Plus(CoordBase(), 0x70); }, VF, 1, -1},
        {"POSIÇÃO", "Y", [] { return Plus(CoordBase(), 0x78); }, VF, 1, -1},
        {"POSIÇÃO", "Altura", [] { return Plus(CoordBase(), 0x74); }, VF, 1, -1},
    };
    return f;
}

// chamado na thread do jogo, a cada tick
static void Tick() {
    if (!g_on) return;
    for (auto& f : Fields()) {
        if (!f.lock) continue;
        uintptr_t a = f.addr(); if (!a) continue;
        if (f.t == VF) Wr<float>(a, f.fv);
        else if (f.t == VI) Wr<int32_t>(a, f.iv);
        else Wr<uint16_t>(a, (uint16_t)f.iv);
    }
}

// ── teleporte ──
static float g_sv[3]; static bool g_saved = false; static float g_drop = 4.0f;
static void SavePos() {
    uintptr_t c = CoordBase(); float v[3];
    if (Rd(c + 0x70, v[0]) && Rd(c + 0x78, v[1]) && Rd(c + 0x74, v[2])) { memcpy(g_sv, v, 12); g_saved = true; g_status = "Posição salva."; }
    else g_status = "Posição ainda não capturada.";
}
static void RestorePos() {
    uintptr_t c = CoordBase();
    if (!g_saved || !c) { g_status = "Nada salvo."; return; }
    Wr(c + 0x70, g_sv[0]); Wr(c + 0x78, g_sv[1]); Wr(c + 0x74, g_sv[2] + g_drop);
    g_status = "Posição restaurada.";
}
static void TeleportWaypoint(bool longDist) {
    uintptr_t w = Get(S_WAYPT), ic = Get(S_MAPICON), c = CoordBase();
    if (!w || !ic || !c) { g_status = "Abra o mapa e marque um ponto primeiro."; return; }
    float mx = 0, my = 0, mz = 0, px = 0, py = 0, cx = 0, cy = 0;
    Rd(w - 0x1C, mx); Rd(w - 0x14, my); Rd(w - 0x18, mz);
    Rd(ic + 0x208, px); Rd(ic + 0x210, py); Rd(c + 0x70, cx); Rd(c + 0x78, cy);
    if (mx + my + mz == 0) { g_status = "Nenhum marcador no mapa."; return; }
    float nx = cx + (mx - px), ny = cy + (my - py), nz = mz + 3.0f;
    if (!longDist && (fabsf(nx) >= 1500 || fabsf(ny) >= 1500)) { g_status = "Longe demais: ative \"longa distância\"."; return; }
    Wr(c + 0x70, nx); Wr(c + 0x78, ny); Wr(c + 0x74, nz);
    g_status = "Teleportado para o marcador.";
}
static void OnHotkey(WPARAM vk) {
    if (!g_on) return;
    if (vk == VK_F11) SavePos();
    if (vk == VK_F12) RestorePos();
}

// ── trainer no HUD compacto (teclado numérico) ──
static float g_pstep = 5.0f;   // passo de X/Y/altura
struct CRow { char label[40]; char value[32]; bool locked; };
static float StepFor(const Field& f) {
    const char* n = f.name;
    if (!strcmp(n, "X") || !strcmp(n, "Y") || !strcmp(n, "Altura")) return g_pstep;
    if (!strcmp(n, "Sucata")) return 100;
    if (!strcmp(n, "Fúria")) return 50;
    if (!strcmp(n, "Hora do dia")) return 0.5f;
    if (!strncmp(n, "Munição", 8) || !strcmp(n, "Boost") || !strncmp(n, "Água", 5)) return 5;
    if (!strcmp(n, "Nível de lenda") || !strcmp(n, "Griffa")) return 1;
    return 10;   // vida, vida do carro, combustível
}
static int CompactCount() { return g_on ? 2 + (int)Fields().size() + 4 : 1; }
static CRow CompactRow(int i) {
    CRow r{};
    auto& F = Fields(); const int nf = (int)F.size();
    if (!g_on) { snprintf(r.label, sizeof r.label, "Ativar cheats"); snprintf(r.value, sizeof r.value, "5"); return r; }
    if (i == 0) { snprintf(r.label, sizeof r.label, "Cheats"); snprintf(r.value, sizeof r.value, "ATIVOS"); }
    else if (i == 1) {
        snprintf(r.label, sizeof r.label, "Godmode");
        snprintf(r.value, sizeof r.value, "%s", *(uint8_t*)SL(S_GOD) ? "LIGADO" : "DESLIGADO");
    } else if (i < 2 + nf) {
        Field& f = F[i - 2];
        snprintf(r.label, sizeof r.label, "%s", f.name);
        uintptr_t a = f.addr();
        if (!a) snprintf(r.value, sizeof r.value, "--");
        else if (f.t == VF) { float v = 0; Rd(a, v); snprintf(r.value, sizeof r.value, "%.1f", v); }
        else if (f.t == VI) { int32_t v = 0; Rd(a, v); snprintf(r.value, sizeof r.value, "%d", v); }
        else { uint16_t v = 0; Rd(a, v); snprintf(r.value, sizeof r.value, "%d", (int)v); }
        r.locked = f.lock;
    } else {
        static const char* A[] = {"Salvar posição", "Restaurar posição", "Ir ao marcador", "Marcador (longe)"};
        snprintf(r.label, sizeof r.label, "%s", A[std::min(3, i - 2 - nf)]);
    }
    return r;
}
static void CompactAdjust(int i, int dir) {
    if (!g_on) return;
    auto& F = Fields(); const int nf = (int)F.size();
    if (i == 1) { uint8_t* g = (uint8_t*)SL(S_GOD); *g = !*g; return; }
    if (i < 2 || i >= 2 + nf) return;
    Field& f = F[i - 2]; uintptr_t a = f.addr(); if (!a) return;
    const float st = StepFor(f) * dir;
    if (f.t == VF) { float v = 0; if (!Rd(a, v)) return; v += st; Wr(a, v); f.fv = v; }
    else if (f.t == VI) { int32_t v = 0; if (!Rd(a, v)) return; v += (int)st; Wr<int32_t>(a, v); f.iv = v; }
    else { uint16_t w = 0; if (!Rd(a, w)) return; int v = std::max(0, std::min(65535, (int)w + (int)st)); Wr<uint16_t>(a, (uint16_t)v); f.iv = v; }
}
static void CompactMax(int i) {
    auto& F = Fields();
    if (!g_on || i < 2 || i >= 2 + (int)F.size()) return;
    Field& f = F[i - 2];
    if (f.maxBtn > 0 && f.addr()) { Wr<float>(f.addr(), f.maxBtn); f.fv = f.maxBtn; }
}
static void CompactActivate(int i) {
    if (!g_on) { Enable(); return; }
    if (i == 0) { Disable(); return; }
    if (i == 1) { CompactAdjust(1, 1); return; }
    auto& F = Fields(); const int nf = (int)F.size();
    if (i < 2 + nf) {
        Field& f = F[i - 2];
        if (f.lock) { f.lock = false; return; }
        uintptr_t a = f.addr(); if (!a) return;
        if (f.t == VF) Rd(a, f.fv);
        else if (f.t == VI) Rd(a, f.iv);
        else { uint16_t w = 0; Rd(a, w); f.iv = w; }
        f.lock = true;
        return;
    }
    switch (i - 2 - nf) { case 0: SavePos(); break; case 1: RestorePos(); break; case 2: TeleportWaypoint(false); break; default: TeleportWaypoint(true); }
}
static const char* CompactHint(int i) {
    if (!g_on) return "Carregue o save antes de ativar.";
    const int nf = (int)Fields().size();
    if (i == 0) return "5 desativa e restaura o jogo.";
    if (i == 1) return "4/6 ou 5 liga e desliga.";
    if (i < 2 + nf) return Fields()[i - 2].maxBtn > 0 ? "4/6 valor  5 travar  9 máximo." : "4/6 muda o valor  5 trava.";
    return "5 executa. O marcador vem do mapa.";
}

// ── interface ──
static void DrawTab(float S, ImVec4 accent, ImVec4 dim) {
    ImGui::BeginChild("trainer", {0, ImGui::GetContentRegionAvail().y}, ImGuiChildFlags_AlwaysUseWindowPadding);
    if (!g_on) {
        ImGui::TextWrapped("Carregue o save por completo e então ative. Os valores aparecem depois que o jogo os usa "
                           "(ex.: gaste/colete algo, abra o mapa, entre no carro).");
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, accent);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.05f, 0.02f, 1));
        if (ImGui::Button("ATIVAR CHEATS", {260 * S, 44 * S})) Enable();
        ImGui::PopStyleColor(2);
    } else {
        if (ImGui::Button("Desativar")) Disable();
        ImGui::SameLine(); ImGui::TextColored(accent, "%s", g_status.c_str());
        ImGui::Separator();
        bool god = *(uint8_t*)SL(S_GOD) != 0;
        if (ImGui::Checkbox("Godmode (invulnerável)", &god)) *(uint8_t*)SL(S_GOD) = god ? 1 : 0;
        const char* grp = "";
        for (auto& f : Fields()) {
            if (strcmp(grp, f.grp) != 0) {
                grp = f.grp; ImGui::Spacing(); ImGui::TextColored(accent, "%s", grp);
                if (!strcmp(grp, "POSIÇÃO")) {   // controles extras antes das linhas
                    ImGui::SameLine(); ImGui::TextDisabled("  F11 salvar  •  F12 restaurar");
                }
            }
            ImGui::PushID(&f);
            uintptr_t a = f.addr();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(f.name);
            ImGui::SameLine(190 * S);
            if (!a) { ImGui::TextColored(dim, "aguardando o jogo usar este valor…"); ImGui::PopID(); continue; }
            ImGui::SetNextItemWidth(170 * S);
            bool ch = false;
            if (f.t == VF) { float v = 0; Rd(a, v); ch = ImGui::DragFloat("##v", &v, f.speed, 0, 0, "%.2f"); if (ch) { Wr(a, v); f.fv = v; } if (!f.lock) f.fv = v; }
            else { int v = 0; if (f.t == VI) Rd(a, v); else { uint16_t w = 0; Rd(a, w); v = w; }
                   ch = ImGui::DragInt("##v", &v, f.speed); if (ch) { if (f.t == VI) Wr<int32_t>(a, v); else Wr<uint16_t>(a, (uint16_t)std::max(0, v)); f.iv = v; }
                   if (!f.lock) f.iv = v; }
            ImGui::SameLine();
            bool was = f.lock;
            if (ImGui::Checkbox("travar", &f.lock) && f.lock && !was) { /* fv/iv já guardam o valor atual */ }
            if (f.maxBtn > 0) { ImGui::SameLine(); if (ImGui::SmallButton("máx")) { Wr<float>(a, f.maxBtn); f.fv = f.maxBtn; } }
            ImGui::PopID();
        }
        ImGui::Spacing(); ImGui::TextColored(accent, "TELEPORTE");
        float& step = g_pstep; static bool longTp = false;
        ImGui::SetNextItemWidth(200 * S); ImGui::SliderFloat("passo", &step, 1, 100, "%.0f m");
        uintptr_t c = CoordBase();
        if (c) {
            const struct { const char* l; int off; float s; } n[] = {{"X-", 0x70, -1}, {"X+", 0x70, 1}, {"Y-", 0x78, -1}, {"Y+", 0x78, 1}, {"Desce", 0x74, -1}, {"Sobe", 0x74, 1}};
            for (int i = 0; i < 6; i++) {
                if (i) ImGui::SameLine();
                if (ImGui::Button(n[i].l)) { float v = 0; if (Rd(c + n[i].off, v)) Wr(c + n[i].off, v + n[i].s * step); }
            }
        }
        if (ImGui::Button("Salvar posição")) SavePos();
        ImGui::SameLine(); if (ImGui::Button("Restaurar posição")) RestorePos();
        ImGui::SetNextItemWidth(120 * S); ImGui::DragFloat("queda ao restaurar", &g_drop, 0.1f, 0, 20, "%.1f m");
        if (ImGui::Button("Teleportar para o marcador do mapa")) TeleportWaypoint(longTp);
        ImGui::SameLine(); ImGui::Checkbox("longa distância", &longTp);
    }
    ImGui::EndChild();
}

}  // namespace cheats
