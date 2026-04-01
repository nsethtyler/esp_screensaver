#include <Arduino.h>
#include <TFT_eSPI.h>
#include <math.h>

// ─── Display ─────────────────────────────────────────────────────────────────
TFT_eSPI tft;
TFT_eSprite spr = TFT_eSprite(&tft);

static const int W        = 320;
static const int H        = 240;
static const int SPRITE_H = 120;

// ─── Sin LUT ─────────────────────────────────────────────────────────────────
static float sinTable[256];

// ─── Effect state ─────────────────────────────────────────────────────────────
static int      effectIndex  = 0;
static bool     showName     = false;
static uint32_t nameShowTime = 0;

// ─── Touch — bit-bang XPT2046 ────────────────────────────────────────────────
#define T_CLK  25
#define T_CS   33
#define T_MOSI 32
#define T_MISO 39

static void touchInit() {
    pinMode(T_CLK,  OUTPUT); digitalWrite(T_CLK, HIGH);
    pinMode(T_CS,   OUTPUT); digitalWrite(T_CS,  HIGH);
    pinMode(T_MOSI, OUTPUT);
    pinMode(T_MISO, INPUT);
}

static uint16_t touchReadReg(uint8_t cmd) {
    digitalWrite(T_CS, LOW);
    for (int i = 7; i >= 0; i--) {
        digitalWrite(T_CLK, LOW);
        digitalWrite(T_MOSI, (cmd >> i) & 1);
        digitalWrite(T_CLK, HIGH);
    }
    uint16_t val = 0;
    for (int i = 15; i >= 0; i--) {
        digitalWrite(T_CLK, LOW);
        if (digitalRead(T_MISO)) val |= (1 << i);
        digitalWrite(T_CLK, HIGH);
    }
    digitalWrite(T_CS, HIGH);
    return val >> 3;
}

static bool touchPressed() {
    uint16_t z1 = touchReadReg(0xB1);
    uint16_t z2 = touchReadReg(0xC1);
    return ((int)z1 + 4095 - (int)z2) > 200;
}

static bool wasTouched = false;

// ═════════════════════════════════════════════════════════════════════════════
// 0 · PLASMA
// ═════════════════════════════════════════════════════════════════════════════
static float plasmaT = 0.0f;

static uint16_t plasmaColor(uint8_t v) {
    uint8_t region = v / 43;
    uint8_t rem = (v - region * 43) * 6;
    uint8_t p = 0, q = 255 - rem, t = rem, r, g, b;
    switch (region) {
        case 0: r=255; g=t;   b=p;   break;
        case 1: r=q;   g=255; b=p;   break;
        case 2: r=p;   g=255; b=t;   break;
        case 3: r=p;   g=q;   b=255; break;
        case 4: r=t;   g=p;   b=255; break;
        default:r=255; g=p;   b=q;   break;
    }
    return tft.color565(r, g, b);
}

static void drawPlasma(int yOff) {
    for (int y = yOff; y < yOff + SPRITE_H; y += 2) {
        float fy = y;
        for (int x = 0; x < W; x += 2) {
            float fx = x;
            float v   = sinTable[(int)(fx * 0.05f + plasmaT * 3.14f) & 0xFF];
            v        += sinTable[(int)(fy * 0.05f + plasmaT * 2.71f) & 0xFF];
            v        += sinTable[(int)((fx+fy)*0.04f + plasmaT*1.57f) & 0xFF];
            float d   = sqrtf((fx-W/2)*(fx-W/2)+(fy-H/2)*(fy-H/2));
            v        += sinTable[(int)(d * 0.08f + plasmaT * 2.0f) & 0xFF];
            spr.fillRect(x, y - yOff, 2, 2, plasmaColor((uint8_t)((v+4.0f)*31.875f)));
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 1 · FIRE
// ═════════════════════════════════════════════════════════════════════════════
static const int FIRE_W = 80, FIRE_H = 60;
static uint8_t  fire[FIRE_W * FIRE_H];
static uint16_t firePalette[256];

static void buildFirePalette() {
    for (int i = 0; i < 256; i++) {
        uint8_t r, g, b;
        if      (i < 64)  { r=0;        g=0;         b=0;        }
        else if (i < 128) { r=(i-64)*4; g=0;         b=0;        }
        else if (i < 192) { r=255;       g=(i-128)*4; b=0;        }
        else              { r=255;       g=255;       b=(i-192)*4;}
        firePalette[i] = tft.color565(r, g, b);
    }
}

static void initFire() {
    memset(fire, 0, sizeof(fire));
    for (int x = 0; x < FIRE_W; x++) fire[(FIRE_H-1)*FIRE_W+x] = 255;
}

static void updateFire() {
    for (int x = 0; x < FIRE_W; x++)
        fire[(FIRE_H-1)*FIRE_W+x] = 220 + random(0, 36);
    for (int y = 0; y < FIRE_H-1; y++)
        for (int x = 0; x < FIRE_W; x++) {
            int below = fire[(y+1)*FIRE_W+x];
            int nx    = constrain(x + random(-1,2), 0, FIRE_W-1);
            fire[y*FIRE_W+nx] = (uint8_t)constrain(below - random(0,3), 0, 255);
        }
}

static void renderFire(int yOff) {
    for (int fy = yOff/4; fy < (yOff+SPRITE_H)/4 && fy < FIRE_H; fy++)
        for (int fx = 0; fx < FIRE_W; fx++)
            spr.fillRect(fx*4, fy*4 - yOff, 4, 4, firePalette[fire[fy*FIRE_W+fx]]);
}

// ═════════════════════════════════════════════════════════════════════════════
// 2 · STARFIELD
// ═════════════════════════════════════════════════════════════════════════════
static const int NUM_STARS = 200;
static const float STAR_SPEED = 8.0f;

struct Star { float x, y, z, scrX, scrY, prevScrX, prevScrY; bool active; };
static Star stars[NUM_STARS];

static void spawnStar(Star &s, bool rndZ = false) {
    s.x = (float)random(-W/2, W/2);
    s.y = (float)random(-H/2, H/2);
    s.z = rndZ ? (float)random(1,W) : (float)W;
    s.prevScrX = -1; s.active = false;
}

static void initStars() { for (auto &s : stars) spawnStar(s, true); }

static void updateStarfield() {
    for (auto &s : stars) {
        s.prevScrX = s.scrX; s.prevScrY = s.scrY;
        s.z -= STAR_SPEED;
        if (s.z <= 0) { spawnStar(s); continue; }
        float nx = s.x/s.z*W+W/2, ny = s.y/s.z*H+H/2;
        if (nx < 0 || nx >= W || ny < 0 || ny >= H) { spawnStar(s); continue; }
        s.scrX = nx; s.scrY = ny; s.active = true;
    }
}

static void renderStarfield(int yOff) {
    for (auto &s : stars) {
        if (!s.active || s.scrY < yOff || s.scrY >= yOff+SPRITE_H) continue;
        uint8_t  b   = (uint8_t)map((long)s.z, 1, W, 255, 30);
        uint16_t col = tft.color565(b, b, b);
        int ex = (int)s.scrX, ey = (int)(s.scrY - yOff);
        if (s.prevScrX >= 0 && s.prevScrY >= 0 && s.prevScrX < W && s.prevScrY < H)
            spr.drawLine((int)s.prevScrX, (int)(s.prevScrY-yOff), ex, ey, col);
        else
            spr.drawPixel(ex, ey, col);
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 3 · DVD
// ═════════════════════════════════════════════════════════════════════════════
static const int DVD_W = 80, DVD_H = 40;
static float    dvdX, dvdY, dvdDX, dvdDY;
static uint16_t dvdColor;
static int      cornerHits = 0;
static bool     dvdCorner  = false;

static void initDVD() {
    dvdX=W/2-DVD_W/2; dvdY=H/2-DVD_H/2; dvdDX=2.0f; dvdDY=1.5f;
    dvdColor = tft.color565(random(100,256),random(100,256),random(100,256));
    cornerHits = 0;
}

static void updateDVD() {
    bool hx=false, hy=false;
    dvdX+=dvdDX; dvdY+=dvdDY;
    if (dvdX<=0)        { dvdX=0;        dvdDX=-dvdDX; hx=true; }
    if (dvdX>=W-DVD_W)  { dvdX=W-DVD_W;  dvdDX=-dvdDX; hx=true; }
    if (dvdY<=0)        { dvdY=0;        dvdDY=-dvdDY; hy=true; }
    if (dvdY>=H-DVD_H)  { dvdY=H-DVD_H;  dvdDY=-dvdDY; hy=true; }
    if (hx||hy) dvdColor = tft.color565(random(100,256),random(100,256),random(100,256));
    dvdCorner = hx && hy;
    if (dvdCorner) cornerHits++;
}

static void renderDVD(int yOff) {
    int ix=(int)dvdX, iy=(int)dvdY;
    spr.drawRect(ix, iy-yOff, DVD_W, DVD_H, dvdColor);
    spr.setTextColor(dvdColor); spr.setTextSize(2);
    spr.setCursor(ix+22, iy-yOff+12); spr.print("DVD");
    if (dvdCorner) {
        spr.setTextColor(TFT_WHITE);
        spr.setCursor(W/2-60, H/2-10-yOff); spr.print("CORNER!!!");
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 4 · TUNNEL
// ═════════════════════════════════════════════════════════════════════════════
static float tunnelT = 0.0f;

static void drawTunnel(int yOff) {
    float cx = W/2.0f, cy = H/2.0f;
    for (int y = yOff; y < yOff+SPRITE_H; y += 2) {
        float fy = y - cy;
        for (int x = 0; x < W; x += 2) {
            float fx    = x - cx;
            float dist  = sqrtf(fx*fx+fy*fy)+0.001f;
            float angle = atan2f(fy, fx);
            float u = 32.0f/dist + tunnelT*3.0f;
            float v = angle*(8.0f/(float)M_PI) + tunnelT*2.0f;
            bool  ck = ((int)floorf(u)^(int)floorf(v))&1;
            float fade = constrain(1.0f - dist/(W*0.75f), 0.0f, 1.0f);
            uint8_t in = (uint8_t)(fade*220);
            spr.fillRect(x, y-yOff, 2, 2, ck
                ? tft.color565(in,(uint8_t)(in*0.5f),0)
                : tft.color565(0,(uint8_t)(in*0.3f),in));
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 5 · MATRIX RAIN
// ═════════════════════════════════════════════════════════════════════════════
static const int MX_COLS = 40, MX_ROWS = 30, MX_CW = 8, MX_CH = 8;

struct MxCol { int head, speed, timer, trail; uint8_t ch[MX_ROWS]; };
static MxCol mx[MX_COLS];

static void initMatrix() {
    for (int c = 0; c < MX_COLS; c++) {
        mx[c].head  = -random(0, MX_ROWS);
        mx[c].speed = random(2, 6);
        mx[c].timer = 0;
        mx[c].trail = random(5, MX_ROWS);
        for (int r = 0; r < MX_ROWS; r++) mx[c].ch[r] = random(0, 26);
    }
}

static void updateMatrix() {
    for (int c = 0; c < MX_COLS; c++) {
        if (--mx[c].timer > 0) continue;
        mx[c].timer = mx[c].speed;
        mx[c].head++;
        if (mx[c].head >= MX_ROWS + mx[c].trail) {
            mx[c].head  = -random(0, MX_ROWS);
            mx[c].trail = random(5, MX_ROWS);
            mx[c].speed = random(2, 6);
        }
        if (mx[c].head >= 0 && mx[c].head < MX_ROWS)
            mx[c].ch[mx[c].head] = random(0, 26);
    }
}

static void renderMatrix(int yOff) {
    spr.setTextSize(1);
    for (int c = 0; c < MX_COLS; c++) {
        int x = c * MX_CW;
        for (int r = 0; r < MX_ROWS; r++) {
            int sy = r * MX_CH - yOff;
            if (sy < -MX_CH || sy >= SPRITE_H) continue;
            int dist = mx[c].head - r;
            if (dist < 0 || dist > mx[c].trail) continue;
            uint16_t col;
            if (dist == 0)
                col = TFT_WHITE;
            else {
                uint8_t bright = (uint8_t)(255 * (1.0f - (float)dist / mx[c].trail));
                col = tft.color565(0, bright, 0);
            }
            spr.setTextColor(col);
            spr.setCursor(x, sy);
            spr.print((char)('A' + mx[c].ch[r]));
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 6 · LISSAJOUS
// ═════════════════════════════════════════════════════════════════════════════
static const int LISS_LEN = 400;
static int16_t lissX[LISS_LEN], lissY[LISS_LEN];
static int     lissHead = 0, lissFull = 0;
static float   lissT = 0.0f, lissA = 3.0f, lissB = 2.0f;

static void initLissajous() {
    lissT = 0.0f; lissHead = 0; lissFull = 0;
    lissA = (float)random(2, 6);
    lissB = (float)random(2, 6);
    while ((int)lissA == (int)lissB) lissB = (float)random(2, 6);
    memset(lissX, -1, sizeof(lissX));
}

static void updateLissajous() {
    lissX[lissHead] = (int16_t)((W/2-20)*sinf(lissA*lissT + lissT*0.3f) + W/2);
    lissY[lissHead] = (int16_t)((H/2-20)*sinf(lissB*lissT) + H/2);
    lissHead = (lissHead+1) % LISS_LEN;
    if (lissHead == 0) lissFull = 1;
    lissT += 0.02f;
    if (lissT > 200.0f) initLissajous();
}

static void renderLissajous(int yOff) {
    int count = lissFull ? LISS_LEN : lissHead;
    for (int i = 0; i < count-1; i++) {
        int a = (lissHead - count + i     + LISS_LEN) % LISS_LEN;
        int b = (lissHead - count + i + 1 + LISS_LEN) % LISS_LEN;
        if (lissX[a] < 0 || lissX[b] < 0) continue;
        float frac = (float)i / count;
        uint8_t r = (uint8_t)(sinf(frac*3.14f)           * 255);
        uint8_t g = (uint8_t)(sinf(frac*3.14f + 2.09f)   * 255);
        uint8_t bv= (uint8_t)(sinf(frac*3.14f + 4.19f)   * 255);
        spr.drawLine(lissX[a], lissY[a]-yOff, lissX[b], lissY[b]-yOff,
                     tft.color565(r, g, bv));
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 7 · SINE WAVE SCROLLER
// ═════════════════════════════════════════════════════════════════════════════
static float sineT = 0.0f;

struct SineWave { float freq, amp, offset, speed; uint8_t r, g, b; };
static const SineWave sineWaves[] = {
    { 1.5f, 60.0f, 0.0f,    1.2f, 255, 80,  0   },
    { 2.5f, 40.0f, 2.094f,  0.8f, 0,   180, 255 },
    { 1.0f, 75.0f, 4.189f,  0.5f, 220, 0,   255 },
};

static void drawSineWaves(int yOff) {
    int cy = H / 2;
    for (auto &w : sineWaves) {
        uint16_t col = tft.color565(w.r, w.g, w.b);
        for (int x = 0; x < W; x++) {
            int y = cy + (int)(w.amp * sinf(w.freq * x * 0.025f + sineT * w.speed + w.offset));
            for (int dy = -2; dy <= 2; dy++) {
                int py = y + dy - yOff;
                if (py >= 0 && py < SPRITE_H) spr.drawPixel(x, py, col);
            }
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 8 · GAME OF LIFE
// ═════════════════════════════════════════════════════════════════════════════
static const int LIFE_W = 80, LIFE_H = 60;
static uint8_t lifeGrid[LIFE_W * LIFE_H];
static uint8_t lifeNext[LIFE_W * LIFE_H];
static uint8_t lifeAge [LIFE_W * LIFE_H];

static void initLife() {
    for (int i = 0; i < LIFE_W * LIFE_H; i++) {
        lifeGrid[i] = random(0, 3) == 0 ? 1 : 0;
        lifeAge[i]  = 0;
    }
}

static void updateLife() {
    int alive = 0;
    for (int y = 0; y < LIFE_H; y++)
        for (int x = 0; x < LIFE_W; x++) {
            int n = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    if (!dx && !dy) continue;
                    n += lifeGrid[((y+dy+LIFE_H)%LIFE_H)*LIFE_W + (x+dx+LIFE_W)%LIFE_W];
                }
            bool cur  = lifeGrid[y*LIFE_W+x];
            bool next = cur ? (n==2||n==3) : (n==3);
            lifeNext[y*LIFE_W+x] = next;
            lifeAge[y*LIFE_W+x]  = next ? (uint8_t)min(255, lifeAge[y*LIFE_W+x]+1) : 0;
            if (next) alive++;
        }
    memcpy(lifeGrid, lifeNext, sizeof(lifeGrid));
    if (alive < 40) initLife();   // respawn if stagnant
}

static void renderLife(int yOff) {
    for (int fy = yOff/4; fy < (yOff+SPRITE_H)/4 && fy < LIFE_H; fy++)
        for (int fx = 0; fx < LIFE_W; fx++) {
            int idx = fy*LIFE_W+fx;
            uint16_t col = TFT_BLACK;
            if (lifeGrid[idx]) {
                uint8_t age = lifeAge[idx];
                col = tft.color565(min(255,(int)age*2), 255, min(255,(int)age));
            }
            spr.fillRect(fx*4, fy*4-yOff, 4, 4, col);
        }
}

// ═════════════════════════════════════════════════════════════════════════════
// 9 · METABALLS
// ═════════════════════════════════════════════════════════════════════════════
static const int NUM_META = 4;
static const uint16_t metaColors[] = { 0xF800, 0x07E0, 0x001F, 0xFFE0 };

struct MetaBall { float x, y, vx, vy; };
static MetaBall meta[NUM_META];

static void initMetaballs() {
    for (int i = 0; i < NUM_META; i++) {
        meta[i] = { (float)random(50,W-50), (float)random(50,H-50),
                    (random(0,2)?1:-1)*(1.0f+random(0,100)*0.02f),
                    (random(0,2)?1:-1)*(1.0f+random(0,100)*0.02f) };
    }
}

static void updateMetaballs() {
    for (auto &m : meta) {
        m.x += m.vx; m.y += m.vy;
        if (m.x<30||m.x>W-30) m.vx=-m.vx;
        if (m.y<30||m.y>H-30) m.vy=-m.vy;
    }
}

static void renderMetaballs(int yOff) {
    const float R2 = 3600.0f, THRESH = 1.0f;
    for (int y = yOff; y < yOff+SPRITE_H; y += 2) {
        for (int x = 0; x < W; x += 2) {
            float sum = 0; int dom = 0; float domF = 0;
            for (int i = 0; i < NUM_META; i++) {
                float dx=x-meta[i].x, dy=y-meta[i].y;
                float f = R2 / (dx*dx+dy*dy+1);
                sum += f;
                if (f > domF) { domF = f; dom = i; }
            }
            uint16_t col;
            if (sum >= THRESH) {
                col = (sum > 2.5f) ? TFT_WHITE : metaColors[dom];
            } else {
                uint8_t g = (uint8_t)constrain(sum*35, 0, 45);
                col = tft.color565(g, g/2, g);
            }
            spr.fillRect(x, y-yOff, 2, 2, col);
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 10 · BOUNCING BALLS
// ═════════════════════════════════════════════════════════════════════════════
static const int NUM_BBALLS = 10;

struct BBall { float x, y, vx, vy, r; uint16_t color; };
static BBall bb[NUM_BBALLS];

static void initBounceBalls() {
    for (auto &b : bb) {
        b.r     = 8 + random(0, 15);
        b.x     = b.r + random(0, (int)(W - b.r*2));
        b.y     = b.r + random(0, (int)(H - b.r*2));
        float spd = 1.5f + random(0,100)*0.03f;
        float ang = random(0, 628)*0.01f;
        b.vx    = cosf(ang)*spd;
        b.vy    = sinf(ang)*spd;
        b.color = tft.color565(random(120,256),random(120,256),random(120,256));
    }
}

static void updateBounceBalls() {
    for (auto &b : bb) {
        b.x += b.vx; b.y += b.vy;
        if (b.x-b.r < 0)    { b.x=b.r;     b.vx= fabsf(b.vx); }
        if (b.x+b.r >= W)   { b.x=W-b.r;   b.vx=-fabsf(b.vx); }
        if (b.y-b.r < 0)    { b.y=b.r;     b.vy= fabsf(b.vy); }
        if (b.y+b.r >= H)   { b.y=H-b.r;   b.vy=-fabsf(b.vy); }
    }
}

static void renderBounceBalls(int yOff) {
    for (auto &b : bb) {
        int cx=(int)b.x, cy=(int)b.y, r=(int)b.r;
        if (cy+r < yOff || cy-r >= yOff+SPRITE_H) continue;
        spr.fillCircle(cx, cy-yOff, r, b.color);
        spr.fillCircle(cx-r/4, cy-yOff-r/4, max(1,r/4), TFT_WHITE);
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 11 · MANDELBROT ZOOM
// ═════════════════════════════════════════════════════════════════════════════
static float mandZoom = 0.005f;
static const float MAND_CX = -0.7269f, MAND_CY = 0.1889f;
static const int   MAND_ITER = 48;

static void initMandelbrot() { mandZoom = 0.005f; }

static void renderMandelbrot(int yOff) {
    for (int py = yOff; py < yOff+SPRITE_H; py += 2) {
        float ci = MAND_CY + (py - H/2) * mandZoom;
        for (int px = 0; px < W; px += 2) {
            float cr = MAND_CX + (px - W/2) * mandZoom;
            float zr = 0, zi = 0;
            int   it = 0;
            while (zr*zr+zi*zi < 4.0f && it < MAND_ITER) {
                float tmp = zr*zr - zi*zi + cr;
                zi = 2*zr*zi + ci; zr = tmp; it++;
            }
            uint16_t col;
            if (it == MAND_ITER) {
                col = TFT_BLACK;
            } else {
                float t = (float)it / MAND_ITER;
                col = tft.color565(
                    (uint8_t)(9*(1-t)*t*t*t*255),
                    (uint8_t)(15*(1-t)*(1-t)*t*t*255),
                    (uint8_t)(8.5f*(1-t)*(1-t)*(1-t)*t*255));
            }
            spr.fillRect(px, py-yOff, 2, 2, col);
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// Overlay
// ═════════════════════════════════════════════════════════════════════════════
static const char* effectNames[] = {
    "Plasma", "Fire", "Starfield", "DVD", "Tunnel",
    "Matrix", "Lissajous", "Sine Waves", "Life", "Metaballs",
    "Balls", "Mandelbrot"
};
static const int NUM_EFFECTS = 12;

static void renderName(int yOff) {
    int nameY = H - 22;
    if (nameY < yOff || nameY >= yOff+SPRITE_H) return;
    const char* name = effectNames[effectIndex];
    spr.setTextColor(TFT_WHITE); spr.setTextSize(2);
    spr.setCursor((W-(int)strlen(name)*12)/2, nameY-yOff);
    spr.print(name);
}

// ═════════════════════════════════════════════════════════════════════════════
// Setup
// ═════════════════════════════════════════════════════════════════════════════
void setup() {
    Serial.begin(115200);

    touchInit();

    pinMode(5, OUTPUT); digitalWrite(5, HIGH);   // SD CS high
    pinMode(21, OUTPUT); digitalWrite(21, HIGH); // backlight

    tft.init();
    tft.setRotation(1);
    tft.fillScreen(TFT_RED);
    delay(300);
    tft.fillScreen(TFT_BLACK);

    spr.setColorDepth(16);
    if (!spr.createSprite(W, SPRITE_H)) {
        tft.setTextColor(TFT_WHITE); tft.setTextSize(2);
        tft.setCursor(10, 100);
        tft.printf("Sprite FAILED heap=%d", ESP.getFreeHeap());
        while (true) delay(1000);
    }

    for (int i = 0; i < 256; i++)
        sinTable[i] = sinf(i * 2.0f * (float)M_PI / 256.0f);

    buildFirePalette();
    initFire(); initStars(); initDVD(); initMatrix();
    initLissajous(); initLife(); initMetaballs(); initBounceBalls();
    initMandelbrot();

    showName = true; nameShowTime = millis();
}

// ═════════════════════════════════════════════════════════════════════════════
// Loop
// ═════════════════════════════════════════════════════════════════════════════
void loop() {
    bool touched = touchPressed();
    if (touched && !wasTouched) {
        effectIndex = (effectIndex + 1) % NUM_EFFECTS;
        showName = true; nameShowTime = millis();
        switch (effectIndex) {
            case 1:  initFire();         break;
            case 2:  initStars();        break;
            case 3:  initDVD();          break;
            case 5:  initMatrix();       break;
            case 6:  initLissajous();    break;
            case 8:  initLife();         break;
            case 9:  initMetaballs();    break;
            case 10: initBounceBalls();  break;
            case 11: initMandelbrot();   break;
            default: break;
        }
    }
    wasTouched = touched;

    // Per-frame state advance (once before both render passes)
    switch (effectIndex) {
        case 0:  plasmaT += 0.05f;             break;
        case 1:  updateFire();                  break;
        case 2:  updateStarfield();             break;
        case 3:  updateDVD();                   break;
        case 4:  tunnelT += 0.03f;             break;
        case 5:  updateMatrix();                break;
        case 6:  updateLissajous();             break;
        case 7:  sineT += 0.03f;               break;
        case 8:  updateLife();                  break;
        case 9:  updateMetaballs();             break;
        case 10: updateBounceBalls();           break;
        case 11: mandZoom *= 0.996f;
                 if (mandZoom < 1e-6f) mandZoom = 0.005f; break;
    }

    bool drawingName = showName && (millis()-nameShowTime < 1500);
    if (showName && !drawingName) showName = false;

    for (int pass = 0; pass < 2; pass++) {
        int yOff = pass * SPRITE_H;
        spr.fillSprite(TFT_BLACK);
        switch (effectIndex) {
            case 0:  drawPlasma(yOff);       break;
            case 1:  renderFire(yOff);       break;
            case 2:  renderStarfield(yOff);  break;
            case 3:  renderDVD(yOff);        break;
            case 4:  drawTunnel(yOff);       break;
            case 5:  renderMatrix(yOff);     break;
            case 6:  renderLissajous(yOff);  break;
            case 7:  drawSineWaves(yOff);    break;
            case 8:  renderLife(yOff);       break;
            case 9:  renderMetaballs(yOff);  break;
            case 10: renderBounceBalls(yOff);break;
            case 11: renderMandelbrot(yOff); break;
        }
        if (drawingName) renderName(yOff);
        spr.pushSprite(0, yOff);
    }
}
