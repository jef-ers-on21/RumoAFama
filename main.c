// RUMO A FAMA - jogo 3D simples para PSP / PPSSPP
// Ande pela cidade, trabalhe, treine, curta e apareca na TV
// ate virar o maior famoso da cidade.

#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

PSP_MODULE_INFO("RumoAFama", 0, 1, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH 512
#define SCR_W 480
#define SCR_H 272
#define RGB(r, g, b) (0xff000000u | ((unsigned)(b) << 16) | ((unsigned)(g) << 8) | (unsigned)(r))

typedef struct {
    unsigned int color;
    float x, y, z;
} Vertex;

static unsigned int __attribute__((aligned(16))) list[262144 / 4];

static int running = 1;

/* ---------- callbacks de saida ---------- */
static int exit_callback(int a1, int a2, void *c) {
    running = 0;
    sceKernelExitGame();
    return 0;
}
static int callback_thread(SceSize args, void *argp) {
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void) {
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
}

/* ---------- dados do jogo ---------- */
typedef struct {
    int gx, gz;
    const char *name;
    const char *act;
    unsigned int col;
} Place;

#define NPLACES 6
static Place places[NPLACES] = {
    { 0,  0, "Casa",           "Dormir (novo dia, energia total)",       0 },
    { 1,  0, "Trabalho",       "Trabalhar (+$60, -20 energia)",          0 },
    {-1,  0, "Academia",       "Treinar (-$20, -15 energia, +carisma)",  0 },
    { 0,  1, "Loja de Roupas", "Comprar visual (-$100, +estilo)",        0 },
    {-1, -1, "Balada",         "Curtir (-$40, -20 energia, +fama)",      0 },
    { 1, -1, "Estudio de TV",  "Aparecer na TV (-30 energia, +fama)",    0 }
};

typedef struct {
    const char *name;
    int fame;
    int rate;
} Rival;

static Rival rivals[5] = {
    { "Lucas Star",  100,  4 },
    { "DJ Mika",     200,  6 },
    { "Bia Vlog",    300,  8 },
    { "Rafa MC",     450, 10 },
    { "Gabriel Top", 600, 12 }
};

static int day = 1, fama = 0, dinheiro = 100, energia = 100, carisma = 0, estilo = 0;
static int won = 0;
static char msg[80] = "";
static int msgt = 0;

static float px = 0.0f, pz = 15.0f, pyaw = 0.0f, cam = 0.0f;
static float gtime = 0.0f;

static void set_msg(const char *s) {
    strncpy(msg, s, sizeof(msg) - 1);
    msg[sizeof(msg) - 1] = 0;
    msgt = 240;
}

static int player_rank(void) {
    int r = 1, i;
    for (i = 0; i < 5; i++)
        if (rivals[i].fame > fama) r++;
    return r;
}

static void check_win(void) {
    if (!won && fama >= 1000 && player_rank() == 1) {
        won = 1;
        set_msg("PARABENS! VOCE E O MAIOR FAMOSO DA CIDADE!");
    }
}

static void do_action(int p) {
    char buf[80];
    switch (p) {
    case 0: /* casa */
        day++;
        energia = 100;
        {
            int i;
            for (i = 0; i < 5; i++) rivals[i].fame += rivals[i].rate;
        }
        sprintf(buf, "Voce dormiu. Comecou o dia %d.", day);
        set_msg(buf);
        break;
    case 1: /* trabalho */
        if (energia < 20) { set_msg("Sem energia! Va dormir em casa."); break; }
        energia -= 20; dinheiro += 60; fama += 1;
        set_msg("Voce trabalhou: +$60");
        break;
    case 2: /* academia */
        if (dinheiro < 20) { set_msg("Dinheiro insuficiente."); break; }
        if (energia < 15) { set_msg("Sem energia! Va dormir em casa."); break; }
        dinheiro -= 20; energia -= 15; carisma += 3;
        if (carisma > 100) carisma = 100;
        set_msg("Treino feito: +3 carisma");
        break;
    case 3: /* loja */
        if (dinheiro < 100) { set_msg("Dinheiro insuficiente."); break; }
        dinheiro -= 100; estilo += 5;
        if (estilo > 100) estilo = 100;
        set_msg("Novo visual: +5 estilo");
        break;
    case 4: /* balada */
        if (dinheiro < 40) { set_msg("Dinheiro insuficiente."); break; }
        if (energia < 20) { set_msg("Sem energia! Va dormir em casa."); break; }
        {
            int g = 5 + carisma / 10 + estilo / 10;
            dinheiro -= 40; energia -= 20; fama += g;
            sprintf(buf, "Voce bombou na balada: +%d fama", g);
            set_msg(buf);
        }
        break;
    case 5: /* estudio tv */
        if (fama < 30) { set_msg("Ninguem te conhece ainda... (precisa 30 fama)"); break; }
        if (energia < 30) { set_msg("Sem energia! Va dormir em casa."); break; }
        {
            int g = 15 + (carisma + estilo) / 8;
            energia -= 30; fama += g; dinheiro += 80;
            sprintf(buf, "Voce apareceu na TV: +%d fama, +$80", g);
            set_msg(buf);
        }
        break;
    }
    check_win();
}

/* ---------- desenho ---------- */
static unsigned int shade(unsigned int c, float f) {
    unsigned r = c & 0xff, g = (c >> 8) & 0xff, b = (c >> 16) & 0xff;
    r = (unsigned)(r * f); g = (unsigned)(g * f); b = (unsigned)(b * f);
    return RGB(r, g, b);
}

static void put_quad(Vertex *v, const float p[4][3], unsigned int col) {
    static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
    int i;
    for (i = 0; i < 6; i++) {
        v[i].color = col;
        v[i].x = p[idx[i]][0];
        v[i].y = p[idx[i]][1];
        v[i].z = p[idx[i]][2];
    }
}

static void draw_box(float cx, float cz, float hw, float hd, float y0, float y1, unsigned int col) {
    float x0 = cx - hw, x1 = cx + hw, z0 = cz - hd, z1 = cz + hd;
    Vertex *v = (Vertex *)sceGuGetMemory(30 * sizeof(Vertex));
    float top[4][3] = { {x0, y1, z0}, {x1, y1, z0}, {x1, y1, z1}, {x0, y1, z1} };
    float s1[4][3]  = { {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1} };
    float s2[4][3]  = { {x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0} };
    float s3[4][3]  = { {x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1} };
    float s4[4][3]  = { {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0} };
    put_quad(v,      top, col);
    put_quad(v + 6,  s1,  shade(col, 0.80f));
    put_quad(v + 12, s2,  shade(col, 0.65f));
    put_quad(v + 18, s3,  shade(col, 0.75f));
    put_quad(v + 24, s4,  shade(col, 0.60f));
    sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 30, 0, v);
}

static void draw_flat(float x0, float z0, float x1, float z1, float y, unsigned int col) {
    Vertex *v = (Vertex *)sceGuGetMemory(6 * sizeof(Vertex));
    float p[4][3] = { {x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1} };
    put_quad(v, p, col);
    sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, v);
}

static void rect2d(float x0, float y0, float x1, float y1, unsigned int col) {
    Vertex *v = (Vertex *)sceGuGetMemory(6 * sizeof(Vertex));
    float p[4][3] = { {x0, y0, 0}, {x1, y0, 0}, {x1, y1, 0}, {x0, y1, 0} };
    put_quad(v, p, col);
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, 0, v);
}

static int blocked(float x, float z) {
    int gx, gz;
    if (fabsf(x) > 72.0f || fabsf(z) > 72.0f) return 1;
    for (gx = -2; gx <= 2; gx++)
        for (gz = -2; gz <= 2; gz++)
            if (fabsf(x - gx * 30.0f) < 9.1f && fabsf(z - gz * 30.0f) < 9.1f) return 1;
    return 0;
}

static int place_at(int gx, int gz) {
    int i;
    for (i = 0; i < NPLACES; i++)
        if (places[i].gx == gx && places[i].gz == gz) return i;
    return -1;
}

static int near_place(void) {
    int i;
    for (i = 0; i < NPLACES; i++) {
        float mx = places[i].gx * 30.0f, mz = places[i].gz * 30.0f + 11.0f;
        float dx = px - mx, dz = pz - mz;
        if (dx * dx + dz * dz < 5.0f * 5.0f) return i;
    }
    return -1;
}

static void draw_world(void) {
    static const unsigned int pal[6] = {
        RGB(150, 150, 165), RGB(170, 140, 120), RGB(120, 140, 170),
        RGB(160, 160, 120), RGB(130, 110, 100), RGB(110, 150, 150)
    };
    int gx, gz, i;
    static const float roadc[4] = { -45.0f, -15.0f, 15.0f, 45.0f };

    /* chao / ruas */
    draw_flat(-110, -110, 110, 110, 0.0f, RGB(70, 72, 78));

    for (gx = -2; gx <= 2; gx++) {
        for (gz = -2; gz <= 2; gz++) {
            float cx = gx * 30.0f, cz = gz * 30.0f;
            int p = place_at(gx, gz);
            unsigned int col;
            float h;
            draw_box(cx, cz, 9.0f, 9.0f, 0.0f, 0.2f, RGB(120, 170, 110)); /* calcada */
            if (p >= 0) {
                col = places[p].col;
                h = 14.0f;
            } else {
                col = pal[((gx + 3) * 5 + (gz + 3) * 3) % 6];
                h = 8.0f + (float)((((gx + 3) * 5 + (gz + 3) * 3) % 5) * 4);
            }
            draw_box(cx, cz, 8.0f, 8.0f, 0.2f, h, col);
        }
    }

    /* marcadores dos lugares */
    for (i = 0; i < NPLACES; i++) {
        float mx = places[i].gx * 30.0f, mz = places[i].gz * 30.0f + 11.0f;
        float bob = 0.3f * sinf(gtime * 3.0f);
        draw_box(mx, mz, 2.0f, 2.0f, 0.0f, 0.3f, places[i].col);
        draw_box(mx, mz, 0.4f, 0.4f, 0.3f, 4.0f + bob, places[i].col);
    }

    /* fas na rua (crescem com a fama) */
    {
        int n = fama / 60;
        if (n > 16) n = 16;
        for (i = 0; i < n; i++) {
            float x, z, bob = 0.15f * sinf(gtime * 4.0f + i);
            unsigned int cc = RGB(60 + (i * 37) % 180, 60 + (i * 71) % 180, 60 + (i * 53) % 180);
            if (i % 2) {
                x = roadc[i % 4];
                z = (float)((i * 17) % 120) - 60.0f;
            } else {
                x = (float)((i * 17) % 120) - 60.0f;
                z = roadc[(i + 1) % 4];
            }
            draw_box(x, z, 0.45f, 0.45f, 0.0f + bob, 1.5f + bob, cc);
            draw_box(x, z, 0.3f, 0.3f, 1.5f + bob, 2.0f + bob, RGB(240, 200, 160));
        }
    }

    /* jogador */
    {
        int r = 30 + estilo * 2, b = 220 - estilo * 2;
        if (r > 255) r = 255;
        if (b < 20) b = 20;
        draw_box(px, pz, 0.5f, 0.5f, 0.0f, 1.6f, RGB(r, 90, b));
        draw_box(px, pz, 0.35f, 0.35f, 1.6f, 2.2f, RGB(240, 200, 160));
        draw_box(px + sinf(pyaw) * 0.55f, pz + cosf(pyaw) * 0.55f, 0.15f, 0.15f, 1.7f, 1.9f, RGB(255, 255, 255));
    }
}

static void init_gu(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_W, SCR_H, (void *)0x88000, BUF_WIDTH);
    sceGuDepthBuffer((void *)0x110000, BUF_WIDTH);
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuFrontFace(GU_CW);
    sceGuShadeModel(GU_SMOOTH);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

int main(void) {
    SceCtrlData pad;
    unsigned int prev = 0;
    int draw_off = 0, disp_off = 0x88000;
    int i, j;

    setup_callbacks();
    pspDebugScreenInit();
    pspDebugScreenEnableBackColor(0);
    init_gu();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    for (i = 0; i < NPLACES; i++) {
        static const unsigned int cols[NPLACES] = {
            RGB(235, 235, 245), RGB(230, 180, 60), RGB(60, 190, 90),
            RGB(230, 90, 180), RGB(160, 70, 230), RGB(240, 70, 70)
        };
        places[i].col = cols[i];
    }
    set_msg("Bem-vindo! Va ate os marcadores brilhantes e aperte X.");

    while (running) {
        float ax, ay, dx, dz, len, nx, nz;
        int np;

        sceCtrlReadBufferPositive(&pad, 1);
        gtime += 1.0f / 60.0f;

        /* camera */
        if (pad.Buttons & PSP_CTRL_LTRIGGER) cam -= 0.04f;
        if (pad.Buttons & PSP_CTRL_RTRIGGER) cam += 0.04f;

        /* movimento */
        ax = ((int)pad.Lx - 128) / 128.0f;
        ay = ((int)pad.Ly - 128) / 128.0f;
        if (fabsf(ax) < 0.25f) ax = 0;
        if (fabsf(ay) < 0.25f) ay = 0;
        if (pad.Buttons & PSP_CTRL_UP) ay = -1;
        if (pad.Buttons & PSP_CTRL_DOWN) ay = 1;
        if (pad.Buttons & PSP_CTRL_LEFT) ax = -1;
        if (pad.Buttons & PSP_CTRL_RIGHT) ax = 1;
        {
            float fx = sinf(cam), fz = cosf(cam);
            float rx = -fz, rz = fx;
            dx = fx * (-ay) + rx * ax;
            dz = fz * (-ay) + rz * ax;
        }
        len = sqrtf(dx * dx + dz * dz);
        if (len > 0.01f) {
            if (len > 1.0f) { dx /= len; dz /= len; }
            nx = px + dx * 0.4f;
            nz = pz + dz * 0.4f;
            if (!blocked(nx, pz)) px = nx;
            if (!blocked(px, nz)) pz = nz;
            pyaw = atan2f(dx, dz);
        }

        /* acao */
        np = near_place();
        if (np >= 0 && (pad.Buttons & PSP_CTRL_CROSS) && !(prev & PSP_CTRL_CROSS)) do_action(np);
        prev = pad.Buttons;
        if (msgt > 0) msgt--;

        /* ---- render ---- */
        sceGuStart(GU_DIRECT, list);
        sceGuEnable(GU_DEPTH_TEST);
        sceGuClearColor(0xffe0b070);
        sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

        sceGumMatrixMode(GU_PROJECTION);
        sceGumLoadIdentity();
        sceGumPerspective(60.0f, 480.0f / 272.0f, 0.5f, 300.0f);

        sceGumMatrixMode(GU_VIEW);
        sceGumLoadIdentity();
        {
            ScePspFVector3 eye, center, up;
            eye.x = px - sinf(cam) * 13.0f;
            eye.y = 9.0f;
            eye.z = pz - cosf(cam) * 13.0f;
            center.x = px; center.y = 1.0f; center.z = pz;
            up.x = 0; up.y = 1; up.z = 0;
            sceGumLookAt(&eye, &center, &up);
        }
        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();

        draw_world();

        /* HUD: fundos translucidos */
        sceGuDisable(GU_DEPTH_TEST);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        rect2d(0, 0, 480, 26, 0xb0000000);
        rect2d(296, 26, 480, 86, 0xb0000000);
        rect2d(0, 228, 480, 272, 0xb0000000);
        sceGuDisable(GU_BLEND);

        sceGuFinish();
        sceGuSync(0, 0);

        /* HUD: textos */
        pspDebugScreenSetOffset(draw_off);
        pspDebugScreenSetTextColor(0xffffffff);
        pspDebugScreenSetXY(0, 0);
        pspDebugScreenPrintf("Dia %d   Fama %d   Rank #%d/6   $%d", day, fama, player_rank(), dinheiro);
        pspDebugScreenSetXY(0, 1);
        pspDebugScreenPrintf("Energia %d  Carisma %d  Estilo %d", energia, carisma, estilo);
        pspDebugScreenSetXY(0, 2);
        pspDebugScreenPrintf("L/R: girar camera  Meta: 1000 fama e #1");

        {
            /* ranking ordenado */
            const char *nm[6];
            int fm[6], me[6];
            int a, b;
            for (a = 0; a < 5; a++) { nm[a] = rivals[a].name; fm[a] = rivals[a].fame; me[a] = 0; }
            nm[5] = "VOCE"; fm[5] = fama; me[5] = 1;
            for (a = 0; a < 6; a++)
                for (b = a + 1; b < 6; b++)
                    if (fm[b] > fm[a]) {
                        int t = fm[a]; const char *s = nm[a]; int m = me[a];
                        fm[a] = fm[b]; nm[a] = nm[b]; me[a] = me[b];
                        fm[b] = t; nm[b] = s; me[b] = m;
                    }
            pspDebugScreenSetXY(38, 3);
            pspDebugScreenPrintf("-- RANKING --");
            for (a = 0; a < 6; a++) {
                pspDebugScreenSetXY(38, 4 + a);
                pspDebugScreenSetTextColor(me[a] ? 0xff00ffff : 0xffffffff);
                pspDebugScreenPrintf("%d %-11s %4d", a + 1, nm[a], fm[a]);
            }
            pspDebugScreenSetTextColor(0xffffffff);
        }

        j = near_place();
        if (j >= 0) {
            pspDebugScreenSetXY(0, 30);
            pspDebugScreenSetTextColor(0xff00ff00);
            pspDebugScreenPrintf("%s", places[j].name);
            pspDebugScreenSetXY(0, 31);
            pspDebugScreenSetTextColor(0xffffffff);
            pspDebugScreenPrintf("[X] %s", places[j].act);
        } else {
            pspDebugScreenSetXY(0, 30);
            pspDebugScreenPrintf("Va ate um marcador brilhante na rua.");
        }
        if (msgt > 0) {
            pspDebugScreenSetXY(0, 33);
            pspDebugScreenSetTextColor(0xff00ffff);
            pspDebugScreenPrintf("%s", msg);
            pspDebugScreenSetTextColor(0xffffffff);
        }

        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
        { int t = draw_off; draw_off = disp_off; disp_off = t; }
    }

    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
