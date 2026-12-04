
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "ppu.h"
#include "snes.h"
#include "statehandler.h"

// array for layer definitions per mode:
//   0-7: mode 0-7; 8: mode 1 + l3prio; 9: mode 7 + extbg

//   0-3; layers 1-4; 4: sprites; 5: nonexistent
static const int layersPerMode[10][12] = {
  {4, 0, 1, 4, 0, 1, 4, 2, 3, 4, 2, 3},
  {4, 0, 1, 4, 0, 1, 4, 2, 4, 2, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 4, 0, 4, 5, 5, 5, 5, 5, 5},
  {4, 4, 4, 0, 4, 5, 5, 5, 5, 5, 5, 5},
  {2, 4, 0, 1, 4, 0, 1, 4, 4, 2, 5, 5},
  {4, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5, 5}
};

static const int prioritysPerMode[10][12] = {
  {3, 1, 1, 2, 0, 0, 1, 1, 1, 0, 0, 0},
  {3, 1, 1, 2, 0, 0, 1, 1, 0, 0, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 0, 0, 5, 5, 5, 5, 5, 5},
  {3, 2, 1, 0, 0, 5, 5, 5, 5, 5, 5, 5},
  {1, 3, 1, 1, 2, 0, 0, 1, 0, 0, 5, 5},
  {3, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5, 5}
};

static const int layerCountPerMode[10] = {
  12, 10, 8, 8, 8, 8, 6, 5, 10, 7
};

static const int bitDepthsPerMode[10][4] = {
  {2, 2, 2, 2},
  {4, 4, 2, 5},
  {4, 4, 5, 5},
  {8, 4, 5, 5},
  {8, 2, 5, 5},
  {4, 2, 5, 5},
  {4, 5, 5, 5},
  {8, 5, 5, 5},
  {4, 4, 2, 5},
  {8, 7, 5, 5}
};

static const int spriteSizes[8][2] = {
  {8, 16}, {8, 32}, {8, 64}, {16, 32},
  {16, 64}, {32, 64}, {16, 32}, {16, 32}
};

static void ppu_handlePixel(Ppu* ppu, int x, int y);
static int ppu_getPixel(Ppu* ppu, int x, int y, bool sub, int* r, int* g, int* b);
static uint16_t ppu_getOffsetValue(Ppu* ppu, int col, int row);
static int ppu_getPixelForBgLayer(Ppu* ppu, int x, int y, int layer, bool priority);
static void ppu_handleOPT(Ppu* ppu, int layer, int* lx, int* ly);
static void ppu_calculateMode7Starts(Ppu* ppu, int y);
static int ppu_getPixelForMode7(Ppu* ppu, int x, int layer, bool priority);
static bool ppu_getWindowState(Ppu* ppu, int layer, int x);
static void ppu_prepareLine(Ppu* ppu, int y);
static void ppu_evaluateSprites(Ppu* ppu, int line);
static uint16_t ppu_getVramRemap(Ppu* ppu);

// Bit 7-i of a byte in byte i (see ppu_getPixelForBgLayer). Filled once, by the first
// ppu_init: a second emulator made later (the launcher art) leaves it alone while the game's
// reads it.
static uint64_t planeSpread[256];

Ppu* ppu_init(Snes* snes) {
  if(planeSpread[255] == 0) for(int v = 0; v < 256; v++) {
    uint64_t s = 0;
    for(int i = 0; i < 8; i++) s |= (uint64_t)((v >> (7 - i)) & 1) << (8 * i);
    planeSpread[v] = s;
  }
  Ppu* ppu = malloc(sizeof(Ppu));
  ppu->snes = snes;
  ppu->wideExtra = 0;
  ppu->wideWrap = 0;
  ppu->wideBackdrop = false;
  ppu->forceMain = 0;
  ppu->textLayer = 2;
  memset(ppu->winEdges, 0, sizeof(ppu->winEdges));
  memset(ppu->winEdgesPrev, 0, sizeof(ppu->winEdgesPrev));
  ppu->frameStartHook = NULL;
  ppu->frameStartUser = NULL;
  ppu->snapSrc = NULL;
  ppu->skipRender = false;
  ppu->lineFast = false;
  ppu->noStdOutput = false;
  ppu->briLutFor = -1;
  ppu->bgCacheGen = 1;
  memset(ppu->bgCache, 0, sizeof(ppu->bgCache));
  ppu->camAdrX = ppu->camAdrY = 0;
  ppu->scrollFixX = ppu->scrollFixY = 0;
  ppu->snapLen[0] = ppu->snapLen[1] = 0;
  ppu->bg3Mask = false;
  ppu->bg3CellMaskOn = false;
  ppu->bg3MaskX0 = ppu->bg3MaskX1 = ppu->bg3MaskY0 = ppu->bg3MaskY1 = 0;
  ppu_setPixelOutputFormat(ppu, ppu_pixelOutputFormatBGRX);
  return ppu;
}

void ppu_free(Ppu* ppu) {
  free(ppu);
}

void ppu_reset(Ppu* ppu) {
  memset(ppu->vram, 0, sizeof(ppu->vram));
  ppu->vramPointer = 0;
  ppu->vramIncrementOnHigh = false;
  ppu->vramIncrement = 1;
  ppu->vramRemapMode = 0;
  ppu->vramReadBuffer = 0;
  memset(ppu->cgram, 0, sizeof(ppu->cgram));
  ppu->cgramPointer = 0;
  ppu->cgramSecondWrite = false;
  ppu->cgramBuffer = 0;
  memset(ppu->oam, 0, sizeof(ppu->oam));
  memset(ppu->highOam, 0, sizeof(ppu->highOam));
  ppu->oamAdr = 0;
  ppu->oamAdrWritten = 0;
  ppu->oamInHigh = false;
  ppu->oamInHighWritten = false;
  ppu->oamSecondWrite = false;
  ppu->oamBuffer = 0;
  ppu->objPriority = false;
  ppu->objTileAdr1 = 0;
  ppu->objTileAdr2 = 0;
  ppu->objSize = 0;
  memset(ppu->objPixelBuffer, 0, sizeof(ppu->objPixelBuffer));
  memset(ppu->objPriorityBuffer, 0, sizeof(ppu->objPriorityBuffer));
  ppu->timeOver = false;
  ppu->rangeOver = false;
  ppu->objInterlace = false;
  for(int i = 0; i < 4; i++) {
    ppu->bgLayer[i].hScroll = 0;
    ppu->bgLayer[i].vScroll = 0;
    ppu->bgLayer[i].tilemapWider = false;
    ppu->bgLayer[i].tilemapHigher = false;
    ppu->bgLayer[i].tilemapAdr = 0;
    ppu->bgLayer[i].tileAdr = 0;
    ppu->bgLayer[i].bigTiles = false;
    ppu->bgLayer[i].mosaicEnabled = false;
  }
  ppu->scrollPrev = 0;
  ppu->scrollPrev2 = 0;
  ppu->mosaicSize = 1;
  ppu->mosaicStartLine = 1;
  for(int i = 0; i < 5; i++) {
    ppu->layer[i].mainScreenEnabled = false;
    ppu->layer[i].subScreenEnabled = false;
    ppu->layer[i].mainScreenWindowed = false;
    ppu->layer[i].subScreenWindowed = false;
  }
  memset(ppu->m7matrix, 0, sizeof(ppu->m7matrix));
  ppu->m7prev = 0;
  ppu->m7largeField = false;
  ppu->m7charFill = false;
  ppu->m7xFlip = false;
  ppu->m7yFlip = false;
  ppu->m7extBg = false;
  ppu->m7startX = 0;
  ppu->m7startY = 0;
  for(int i = 0; i < 6; i++) {
    ppu->windowLayer[i].window1enabled = false;
    ppu->windowLayer[i].window2enabled = false;
    ppu->windowLayer[i].window1inversed = false;
    ppu->windowLayer[i].window2inversed = false;
    ppu->windowLayer[i].maskLogic = 0;
  }
  ppu->window1left = 0;
  ppu->window1right = 0;
  ppu->window2left = 0;
  ppu->window2right = 0;
  ppu->clipMode = 0;
  ppu->preventMathMode = 0;
  ppu->addSubscreen = false;
  ppu->subtractColor = false;
  ppu->halfColor = false;
  memset(ppu->mathEnabled, 0, sizeof(ppu->mathEnabled));
  ppu->fixedColorR = 0;
  ppu->fixedColorG = 0;
  ppu->fixedColorB = 0;
  ppu->forcedBlank = true;
  ppu->brightness = 0;
  ppu->mode = 0;
  ppu->bg3priority = false;
  ppu->evenFrame = false;
  ppu->pseudoHires = false;
  ppu->overscan = false;
  ppu->frameOverscan = false;
  ppu->interlace = false;
  ppu->frameInterlace = false;
  ppu->directColor = false;
  ppu->hCount = 0;
  ppu->vCount = 0;
  ppu->hCountSecond = false;
  ppu->vCountSecond = false;
  ppu->countersLatched = false;
  ppu->ppu1openBus = 0;
  ppu->ppu2openBus = 0;
  memset(ppu->pixelBuffer, 0, sizeof(ppu->pixelBuffer));
}

void ppu_handleState(Ppu* ppu, StateHandler* sh) {
  sh_handleBools(sh,
    &ppu->vramIncrementOnHigh, &ppu->cgramSecondWrite, &ppu->oamInHigh, &ppu->oamInHighWritten, &ppu->oamSecondWrite,
    &ppu->objPriority, &ppu->timeOver, &ppu->rangeOver, &ppu->objInterlace, &ppu->m7largeField, &ppu->m7charFill,
    &ppu->m7xFlip, &ppu->m7yFlip, &ppu->m7extBg, &ppu->addSubscreen, &ppu->subtractColor, &ppu->halfColor,
    &ppu->mathEnabled[0], &ppu->mathEnabled[1], &ppu->mathEnabled[2], &ppu->mathEnabled[3], &ppu->mathEnabled[4],
    &ppu->mathEnabled[5], &ppu->forcedBlank, &ppu->bg3priority, &ppu->evenFrame, &ppu->pseudoHires, &ppu->overscan,
    &ppu->frameOverscan, &ppu->interlace, &ppu->frameInterlace, &ppu->directColor, &ppu->hCountSecond, &ppu->vCountSecond,
    &ppu->countersLatched, NULL
  );
  sh_handleBytes(sh,
    &ppu->vramRemapMode, &ppu->cgramPointer, &ppu->cgramBuffer, &ppu->oamAdr, &ppu->oamAdrWritten, &ppu->oamBuffer,
    &ppu->objSize, &ppu->scrollPrev, &ppu->scrollPrev2, &ppu->mosaicSize, &ppu->mosaicStartLine, &ppu->m7prev,
    &ppu->window1left, &ppu->window1right, &ppu->window2left, &ppu->window2right, &ppu->clipMode, &ppu->preventMathMode,
    &ppu->fixedColorR, &ppu->fixedColorG, &ppu->fixedColorB, &ppu->brightness, &ppu->mode,
    &ppu->ppu1openBus, &ppu->ppu2openBus, NULL
  );
  sh_handleWords(sh,
    &ppu->vramPointer, &ppu->vramIncrement, &ppu->vramReadBuffer, &ppu->objTileAdr1, &ppu->objTileAdr2,
    &ppu->hCount, &ppu->vCount, NULL
  );
  sh_handleWordsS(sh,
    &ppu->m7matrix[0], &ppu->m7matrix[1], &ppu->m7matrix[2], &ppu->m7matrix[3], &ppu->m7matrix[4], &ppu->m7matrix[5],
    &ppu->m7matrix[6], &ppu->m7matrix[7], NULL
  );
  sh_handleIntsS(sh, &ppu->m7startX, &ppu->m7startY, NULL);
  for(int i = 0; i < 4; i++) {
    sh_handleBools(sh,
      &ppu->bgLayer[i].tilemapWider, &ppu->bgLayer[i].tilemapHigher, &ppu->bgLayer[i].bigTiles,
      &ppu->bgLayer[i].mosaicEnabled, NULL
    );
    sh_handleWords(sh,
      &ppu->bgLayer[i].hScroll, &ppu->bgLayer[i].vScroll, &ppu->bgLayer[i].tilemapAdr, &ppu->bgLayer[i].tileAdr, NULL
    );
  }
  for(int i = 0; i < 5; i++) {
    sh_handleBools(sh,
      &ppu->layer[i].mainScreenEnabled, &ppu->layer[i].subScreenEnabled, &ppu->layer[i].mainScreenWindowed,
      &ppu->layer[i].subScreenWindowed, NULL
    );
  }
  for(int i = 0; i < 6; i++) {
    sh_handleBools(sh,
      &ppu->windowLayer[i].window1enabled, &ppu->windowLayer[i].window1inversed, &ppu->windowLayer[i].window2enabled,
      &ppu->windowLayer[i].window2inversed, NULL
    );
    sh_handleBytes(sh, &ppu->windowLayer[i].maskLogic, NULL);
  }
  sh_handleWordArray(sh, ppu->vram, 0x8000);
  sh_handleWordArray(sh, ppu->cgram, 0x100);
  sh_handleWordArray(sh, ppu->oam, 0x100);
  sh_handleByteArray(sh, ppu->highOam, 0x20);
  sh_handleByteArray(sh, ppu->objPixelBuffer, 256);
  sh_handleByteArray(sh, ppu->objPriorityBuffer, 256);
}

bool ppu_checkOverscan(Ppu* ppu) {
  // called at (0,225)
  ppu->frameOverscan = ppu->overscan; // set if we have a overscan-frame
  return ppu->frameOverscan;
}

void ppu_handleVblank(Ppu* ppu) {
  // called either right after ppu_checkOverscan at (0,225), or at (0,240)
  // The game's logic for the next frame has finished by now and the NMI that follows
  // writes the scroll computed from it, so RAM read here matches the next frame drawn.
  if(ppu->snapSrc) {
    for(int i = 0; i < 2; i++) {
      int n = ppu->snapLen[i] > 512 ? 512 : ppu->snapLen[i];
      memcpy(ppu->snapNext[i], ppu->snapSrc + ppu->snapAdr[i], n);
    }
    if(ppu->camAdrX) {
      ppu->camNextX = ppu->snapSrc[ppu->camAdrX] | ppu->snapSrc[ppu->camAdrX + 1] << 8;
      ppu->camNextY = ppu->snapSrc[ppu->camAdrY] | ppu->snapSrc[ppu->camAdrY + 1] << 8;
    }
  }
  if(!ppu->forcedBlank) {
    ppu->oamAdr = ppu->oamAdrWritten;
    ppu->oamInHigh = ppu->oamInHighWritten;
    ppu->oamSecondWrite = false;
  }
  ppu->frameInterlace = ppu->interlace; // set if we have a interlaced frame
}

void ppu_handleFrameStart(Ppu* ppu) {
  // called at (0, 0)
  ppu->mosaicStartLine = 1;
  ppu->rangeOver = false;
  ppu->timeOver = false;
  ppu->evenFrame = !ppu->evenFrame;
}

void ppu_runLine(Ppu* ppu, int line) {
  // called for lines 1-224/239
  // evaluate sprites
  memset(ppu->wideObjPixel, 0, sizeof(ppu->wideObjPixel));
  ppu->bgCacheGen++;
  if(line == 1) {
    for(int i = 0; i < 128; i++) ppu->sprCx[i] = -1000;

    memcpy(ppu->snapBuf, ppu->snapNext, sizeof(ppu->snapBuf));
    // Scroll hitch: the game holds the whole frame (scroll and sprites) back while it
    // uploads a new tile row or column, though its camera has moved on. scrollFix is how
    // far behind the drawn frame is; the frontend moves the finished picture by it.
    ppu->scrollFixX = ppu->scrollFixY = 0;
    if(ppu->camAdrX && ppu->mode == 1 && ppu->bgLayer[0].tilemapWider) {
      int dx = ((ppu->camNextX - ppu->bgLayer[0].hScroll) & 0x3ff); if(dx >= 512) dx -= 1024;
      int dy = ((ppu->camNextY - ppu->bgLayer[0].vScroll) & 0x3ff); if(dy >= 512) dy -= 1024;
      ppu->rawFixX = dx; ppu->rawFixY = dy;
      if(dx >= -4 && dx <= 4) ppu->scrollFixX = dx;
      if(dy >= -4 && dy <= 4) ppu->scrollFixY = dy;
    }
    memcpy(ppu->winEdgesPrev, ppu->winEdges, sizeof(ppu->winEdges));   // see ppu_windowEdge
    ppu->snapH = ppu->bgLayer[0].hScroll;
    ppu->snapV = ppu->bgLayer[0].vScroll;
    if(ppu->frameStartHook) ppu->frameStartHook(ppu->frameStartUser);
  }
  if(ppu->skipRender) return;   // frame not shown (fast-forward): game state only
  if(!ppu->forcedBlank) ppu_evaluateSprites(ppu, line - 1);
  // actual line
  if(ppu->mode == 7) ppu_calculateMode7Starts(ppu, line);
  // Layers the frontend keeps on for every line (BG2 through the battle letterbox), only
  // while this line is drawn: the game's own register values are put back right after.
  bool keepMain[4];
  for(int l = 0; l < 4; l++) {
    keepMain[l] = ppu->layer[l].mainScreenEnabled;
    if(ppu->forceMain & (1 << l)) ppu->layer[l].mainScreenEnabled = true;
  }
  if(!ppu->forcedBlank) ppu_prepareLine(ppu, line);
  if(ppu->briLutFor != ppu->brightness) {   // 5-bit colour -> 8-bit at the current brightness
    for(int v = 0; v < 32; v++) ppu->briLut[v] = ((v << 3) | (v >> 2)) * ppu->brightness / 15;
    ppu->briLutFor = ppu->brightness;
  }
  int extra = ppu->wideExtra;
  for(int x = -extra; x < 256 + extra; x++) {
    ppu_handlePixel(ppu, x, line);
  }
  for(int l = 0; l < 4; l++) ppu->layer[l].mainScreenEnabled = keepMain[l];
}

void ppu_setPixelOutputFormat(Ppu* ppu, int pixelOutputFormat) {
  ppu->pixelOutputFormat = pixelOutputFormat;
}

static void ppu_handlePixel(Ppu* ppu, int x, int y) {
  int r = 0, r2 = 0;
  int g = 0, g2 = 0;
  int b = 0, b2 = 0;
  if(!ppu->forcedBlank) {
    int mainLayer = ppu_getPixel(ppu, x, y, false, &r, &g, &b);
    ppu->lastMainLayer = mainLayer;
    // widescreen margins with nothing drawn in them stay black: the original game never
    // shows its backdrop colour there, and on fixed screens it is often a bright one
    // (the field map is laid out for the wide view, and a one-colour frame is a fade or
    // flash, so those keep the backdrop colour)
    if((x < 0 || x > 255) && mainLayer == 5 && !ppu->bgLayer[0].tilemapWider && !ppu->wideBackdrop) { r = g = b = 0; }
    bool colorWindowState = ppu->winAny[5] && ppu->winLine[5][x + PPU_WIDE_MAX];
    if(
      ppu->clipMode == 3 ||
      (ppu->clipMode == 2 && colorWindowState) ||
      (ppu->clipMode == 1 && !colorWindowState)
    ) {
      r = 0;
      g = 0;
      b = 0;
    }
    int secondLayer = 5; // backdrop
    bool mathEnabled = mainLayer < 6 && ppu->mathEnabled[mainLayer] && !(
      ppu->preventMathMode == 3 ||
      (ppu->preventMathMode == 2 && colorWindowState) ||
      (ppu->preventMathMode == 1 && !colorWindowState)
    );
    if((mathEnabled && ppu->addSubscreen) || ppu->pseudoHires || ppu->mode == 5 || ppu->mode == 6) {
      secondLayer = ppu_getPixel(ppu, x, y, true, &r2, &g2, &b2);
    }
    // TODO: subscreen pixels can be clipped to black as well
    // TODO: math for subscreen pixels (add/sub sub to main)
    if(mathEnabled) {
      if(ppu->subtractColor) {
        r -= (ppu->addSubscreen && secondLayer != 5) ? r2 : ppu->fixedColorR;
        g -= (ppu->addSubscreen && secondLayer != 5) ? g2 : ppu->fixedColorG;
        b -= (ppu->addSubscreen && secondLayer != 5) ? b2 : ppu->fixedColorB;
      } else {
        r += (ppu->addSubscreen && secondLayer != 5) ? r2 : ppu->fixedColorR;
        g += (ppu->addSubscreen && secondLayer != 5) ? g2 : ppu->fixedColorG;
        b += (ppu->addSubscreen && secondLayer != 5) ? b2 : ppu->fixedColorB;
      }
      if(ppu->halfColor && (secondLayer != 5 || !ppu->addSubscreen)) {
        r >>= 1;
        g >>= 1;
        b >>= 1;
      }
      if(r > 31) r = 31;
      if(g > 31) g = 31;
      if(b > 31) b = 31;
      if(r < 0) r = 0;
      if(g < 0) g = 0;
      if(b < 0) b = 0;
    }
    if(!(ppu->pseudoHires || ppu->mode == 5 || ppu->mode == 6)) {
      r2 = r; g2 = g; b2 = b;
    }
  }
  if(y >= 1 && y <= 239) {
    int main = ppu->forcedBlank ? 5 : ppu->lastMainLayer;
    ppu->wideSource[(y - 1) * PPU_WIDE_W + x + PPU_WIDE_MAX] =
      main == 2 ? 1 : (main == 4 || main == 6) ? (0x80 | ppu->wideObjIndex[x + PPU_WIDE_MAX]) : 0;
    const uint8_t* lut = ppu->briLut;
    ppu->widePixels[(y - 1) * PPU_WIDE_W + x + PPU_WIDE_MAX] = lut[r] << 16 | lut[g] << 8 | lut[b];
  }
  if(x < 0 || x > 255 || ppu->noStdOutput) return;
  int row = (y - 1) + (ppu->evenFrame ? 0 : 239);
  ppu->pixelBuffer[row * 2048 + x * 8 + 0 + ppu->pixelOutputFormat] = ((b2 << 3) | (b2 >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 1 + ppu->pixelOutputFormat] = ((g2 << 3) | (g2 >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 2 + ppu->pixelOutputFormat] = ((r2 << 3) | (r2 >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 4 + ppu->pixelOutputFormat] = ((b << 3) | (b >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 5 + ppu->pixelOutputFormat] = ((g << 3) | (g >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 6 + ppu->pixelOutputFormat] = ((r << 3) | (r >> 2)) * ppu->brightness / 15;
}

// Same result as ppu_getPixel for lines ppu_prepareLine fully covered (lineFast): every
// enabled BG layer comes from its line buffer, so each layer test is a couple of lookups.
static int ppu_getPixelFast(Ppu* ppu, int x, bool sub, int* r, int* g, int* b) {
  int xi = x + PPU_WIDE_MAX;
  int layer = 5, pixel = 0;
  int s = sub ? 1 : 0;
  int n = ppu->fastN[s];
  for(int i = 0; i < n; i++) {
    int curLayer = ppu->fastLayer[s][i];
    if(ppu->fastWin[s][i] && ppu->winLine[curLayer][xi]) continue;
    int curPriority = ppu->fastPrio[s][i];
    int v;
    if(curLayer < 4) {
      v = ppu->bgLine[curLayer][xi];
      if((v >> 15) != curPriority) continue;
      v &= 0x7fff;
    } else {
      if(ppu->wideObjPriority[xi] != curPriority) continue;
      v = ppu->wideObjPixel[xi];
    }
    if(v > 0) { pixel = v; layer = curLayer; break; }
  }
  if(ppu->fastDirect && layer < 4 && bitDepthsPerMode[ppu->mode == 1 && ppu->bg3priority ? 8 : ppu->mode][layer] == 8) {
    *r = ((pixel & 0x7) << 2) | ((pixel & 0x100) >> 7);
    *g = ((pixel & 0x38) >> 1) | ((pixel & 0x200) >> 8);
    *b = ((pixel & 0xc0) >> 3) | ((pixel & 0x400) >> 8);
  } else {
    uint16_t color = ppu->cgram[pixel & 0xff];
    *r = color & 0x1f;
    *g = (color >> 5) & 0x1f;
    *b = (color >> 10) & 0x1f;
  }
  if(layer == 4 && pixel < 0xc0) layer = 6;
  return layer;
}

static int ppu_getPixel(Ppu* ppu, int x, int y, bool sub, int* r, int* g, int* b) {
  if(ppu->lineFast) return ppu_getPixelFast(ppu, x, sub, r, g, b);
  // figure out which color is on this location on main- or subscreen, sets it in r, g, b
  // returns which layer it is: 0-3 for bg layer, 4 or 6 for sprites (depending on palette), 5 for backdrop
  int actMode = ppu->mode == 1 && ppu->bg3priority ? 8 : ppu->mode;
  actMode = ppu->mode == 7 && ppu->m7extBg ? 9 : actMode;
  int layer = 5;
  int pixel = 0;
  for(int i = 0; i < layerCountPerMode[actMode]; i++) {
    int curLayer = layersPerMode[actMode][i];
    int curPriority = prioritysPerMode[actMode][i];
    bool layerActive = false;
    if(!sub) {
      layerActive = ppu->layer[curLayer].mainScreenEnabled && (
        !ppu->layer[curLayer].mainScreenWindowed || !(ppu->winAny[curLayer] && ppu->winLine[curLayer][x + PPU_WIDE_MAX])
      );
    } else {
      layerActive = ppu->layer[curLayer].subScreenEnabled && (
        !ppu->layer[curLayer].subScreenWindowed || !(ppu->winAny[curLayer] && ppu->winLine[curLayer][x + PPU_WIDE_MAX])
      );
    }
    // widescreen: only the field map uses a 64-tile-wide tilemap that the runtime patches fill.
    // A 32-tile-wide layer (title, text windows, fixed screens) would just wrap into the
    // margins and show a duplicate, so leave it out there and let the backdrop show.
    if(layerActive && curLayer < 4 && (x < 0 || x > 255) && !ppu->bgLayer[curLayer].tilemapWider && !(ppu->wideWrap & (1 << curLayer)) && ppu->mode != 7) layerActive = false;
    if(layerActive && curLayer == ppu->textLayer && ppu->bg3Mask && x >= ppu->bg3MaskX0 && x < ppu->bg3MaskX1 &&
       y - 1 >= ppu->bg3MaskY0 && y - 1 < ppu->bg3MaskY1) layerActive = false;
    if(layerActive && curLayer == ppu->textLayer && ppu->bg3CellMaskOn && x >= 0 && x < 256 &&
       ppu->bg3CellMask[(((y + ppu->bgLayer[ppu->textLayer].vScroll) >> 3) & 31) * 32 + (((x + ppu->bgLayer[ppu->textLayer].hScroll) >> 3) & 31)]) layerActive = false;
    if(layerActive && curLayer < 4 && ppu->bgLineOk[curLayer]) {
      int v = ppu->bgLine[curLayer][x + PPU_WIDE_MAX];
      pixel = (v >> 15) == curPriority ? (v & 0x7fff) : 0;
    } else if(layerActive) {
      if(curLayer < 4) {
        // bg layer
        int lx = x;
        int ly = y;
        if(ppu->bgLayer[curLayer].mosaicEnabled && ppu->mosaicSize > 1) {
          lx -= lx % ppu->mosaicSize;
          ly -= (ly - ppu->mosaicStartLine) % ppu->mosaicSize;
        }
        if(ppu->mode == 7) {
          pixel = ppu_getPixelForMode7(ppu, lx, curLayer, curPriority);
        } else {
          lx += ppu->bgLayer[curLayer].hScroll;
          if(ppu->mode == 5 || ppu->mode == 6) {
            lx *= 2;
            lx += (sub || ppu->bgLayer[curLayer].mosaicEnabled) ? 0 : 1;
            if(ppu->interlace) {
              ly *= 2;
              ly += (ppu->evenFrame || ppu->bgLayer[curLayer].mosaicEnabled) ? 0 : 1;
            }
          }
          ly += ppu->bgLayer[curLayer].vScroll;
          if(ppu->mode == 2 || ppu->mode == 4 || ppu->mode == 6) {
            ppu_handleOPT(ppu, curLayer, &lx, &ly);
          }
          pixel = ppu_getPixelForBgLayer(
            ppu, lx & 0x3ff, ly & 0x3ff,
            curLayer, curPriority
          );
        }
      } else {
        // get a pixel from the sprite buffer
        pixel = 0;
        if(ppu->wideObjPriority[x + PPU_WIDE_MAX] == curPriority) pixel = ppu->wideObjPixel[x + PPU_WIDE_MAX];
      }
    }
    if(pixel > 0) {
      layer = curLayer;
      break;
    }
  }
  if(ppu->directColor && layer < 4 && bitDepthsPerMode[actMode][layer] == 8) {
    *r = ((pixel & 0x7) << 2) | ((pixel & 0x100) >> 7);
    *g = ((pixel & 0x38) >> 1) | ((pixel & 0x200) >> 8);
    *b = ((pixel & 0xc0) >> 3) | ((pixel & 0x400) >> 8);
  } else {
    uint16_t color = ppu->cgram[pixel & 0xff];
    *r = color & 0x1f;
    *g = (color >> 5) & 0x1f;
    *b = (color >> 10) & 0x1f;
  }
  if(layer == 4 && pixel < 0xc0) layer = 6; // sprites with palette color < 0xc0
  return layer;
}

static void ppu_handleOPT(Ppu* ppu, int layer, int* lx, int* ly) {
  int x = *lx;
  int y = *ly;
  int column = 0;
  if(ppu->mode == 6) {
    column = ((x - (x & 0xf)) - ((ppu->bgLayer[layer].hScroll * 2) & 0xfff0)) >> 4;
  } else {
    column = ((x - (x & 0x7)) - (ppu->bgLayer[layer].hScroll & 0xfff8)) >> 3;
  }
  if(column > 0) {
    // fetch offset values from layer 3 tilemap
    int valid = layer == 0 ? 0x2000 : 0x4000;
    uint16_t hOffset = ppu_getOffsetValue(ppu, column - 1, 0);
    uint16_t vOffset = 0;
    if(ppu->mode == 4) {
      if(hOffset & 0x8000) {
        vOffset = hOffset;
        hOffset = 0;
      }
    } else {
      vOffset = ppu_getOffsetValue(ppu, column - 1, 1);
    }
    if(ppu->mode == 6) {
      // TODO: not sure if correct
      if(hOffset & valid) *lx = (((hOffset & 0x3f8) + (column * 8)) * 2) | (x & 0xf);
    } else {
      if(hOffset & valid) *lx = ((hOffset & 0x3f8) + (column * 8)) | (x & 0x7);
    }
    // TODO: not sure if correct for interlace
    if(vOffset & valid) *ly = (vOffset & 0x3ff) + (y - ppu->bgLayer[layer].vScroll);
  }
}

static uint16_t ppu_getOffsetValue(Ppu* ppu, int col, int row) {
  int x = col * 8 + ppu->bgLayer[2].hScroll;
  int y = row * 8 + ppu->bgLayer[2].vScroll;
  int tileBits = ppu->bgLayer[2].bigTiles ? 4 : 3;
  int tileHighBit = ppu->bgLayer[2].bigTiles ? 0x200 : 0x100;
  uint16_t tilemapAdr = ppu->bgLayer[2].tilemapAdr + (((y >> tileBits) & 0x1f) << 5 | ((x >> tileBits) & 0x1f));
  if((x & tileHighBit) && ppu->bgLayer[2].tilemapWider) tilemapAdr += 0x400;
  if((y & tileHighBit) && ppu->bgLayer[2].tilemapHigher) tilemapAdr += ppu->bgLayer[2].tilemapWider ? 0x800 : 0x400;
  return ppu->vram[tilemapAdr & 0x7fff];
}

static int ppu_getPixelForBgLayerUncached(Ppu* ppu, int x, int y, int layer, bool priority);

// Speed-up (eb-thor): the original decoded the tile for every pixel and every priority
// pass. Neighbouring pixels share a tile row, so decode its 8 pixels once and serve the
// rest from a small per-layer cache, cleared every line (VRAM and registers only change
// between lines in practice; any VRAM write clears it too).
static int ppu_getPixelForBgLayer(Ppu* ppu, int x, int y, int layer, bool priority) {
  struct BgCache* bc = &ppu->bgCache[layer];
  int kx = x >> 3;
  if(bc->gen != ppu->bgCacheGen || bc->kx != kx || bc->ky != y) {
    bc->gen = ppu->bgCacheGen; bc->kx = kx; bc->ky = y;
    // Same address logic as the per-pixel version, done once for the 8-pixel span
    // (an 8-aligned span never crosses a tile, also with 16-wide tiles).
    int x0 = x & ~7;
    bool wideTiles = ppu->bgLayer[layer].bigTiles || ppu->mode == 5 || ppu->mode == 6;
    int tileBitsX = wideTiles ? 4 : 3;
    int tileHighBitX = wideTiles ? 0x200 : 0x100;
    int tileBitsY = ppu->bgLayer[layer].bigTiles ? 4 : 3;
    int tileHighBitY = ppu->bgLayer[layer].bigTiles ? 0x200 : 0x100;
    uint16_t tilemapAdr = ppu->bgLayer[layer].tilemapAdr + (((y >> tileBitsY) & 0x1f) << 5 | ((x0 >> tileBitsX) & 0x1f));
    if((x0 & tileHighBitX) && ppu->bgLayer[layer].tilemapWider) tilemapAdr += 0x400;
    if((y & tileHighBitY) && ppu->bgLayer[layer].tilemapHigher) tilemapAdr += ppu->bgLayer[layer].tilemapWider ? 0x800 : 0x400;
    uint16_t tile = ppu->vram[tilemapAdr & 0x7fff];
    if(layer == ppu->textLayer && ppu->bg3CellMaskOn) {   // eb-thor: a tile swapped in (see bg3CellSwap)
      uint16_t sw = ppu->bg3CellSwap[((y >> 3) & 31) * 32 + ((x0 >> 3) & 31)];
      if(sw) tile = sw;
    }
    bc->prio = (tile & 0x2000) ? 1 : 0;
    int paletteNum = (tile & 0x1c00) >> 10;
    int row = (tile & 0x8000) ? 7 - (y & 0x7) : (y & 0x7);
    bool hflip = tile & 0x4000;
    int tileNum = tile & 0x3ff;
    if(wideTiles && (((bool) (x0 & 8)) ^ hflip)) tileNum += 1;
    if(ppu->bgLayer[layer].bigTiles && (((bool) (y & 8)) ^ ((bool) (tile & 0x8000)))) tileNum += 0x10;
    int bitDepth = bitDepthsPerMode[ppu->mode][layer];
    if(ppu->mode == 0) paletteNum += 8 * layer;
    int base = ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + row;
    uint16_t p1 = ppu->vram[base & 0x7fff];
    uint16_t p2 = bitDepth > 2 ? ppu->vram[(base + 8) & 0x7fff] : 0;
    uint16_t p3 = bitDepth > 4 ? ppu->vram[(base + 16) & 0x7fff] : 0;
    uint16_t p4 = bitDepth > 4 ? ppu->vram[(base + 24) & 0x7fff] : 0;
    int paletteSize = bitDepth > 4 ? 256 : bitDepth > 2 ? 16 : 4;
    // Planar to one byte per pixel, eight at a time: planeSpread[v] puts bit 7-i of v in
    // byte i (the leftmost pixel first); a flipped tile reads its bytes backwards.
    uint64_t px8 = planeSpread[p1 & 0xff] | planeSpread[p1 >> 8] << 1
                 | planeSpread[p2 & 0xff] << 2 | planeSpread[p2 >> 8] << 3
                 | planeSpread[p3 & 0xff] << 4 | planeSpread[p3 >> 8] << 5
                 | planeSpread[p4 & 0xff] << 6 | planeSpread[p4 >> 8] << 7;
    if(hflip) px8 = __builtin_bswap64(px8);
    int palBase = paletteSize * paletteNum;
    for(int i = 0; i < 8; i++) {
      int pixel = (int)((px8 >> (8 * i)) & 0xff);
      bc->pix[i] = pixel == 0 ? 0 : palBase + pixel;
    }
  }
  if(bc->prio != (priority ? 1 : 0)) return 0;
  return bc->pix[x & 7];
}

// Pixel of a BG layer at VRAM-space (x, y) with its tile priority in bit 15.
static inline int ppu_bgFetch(Ppu* ppu, int x, int y, int layer) {
  struct BgCache* bc = &ppu->bgCache[layer];
  if(bc->gen != ppu->bgCacheGen || bc->kx != (x >> 3) || bc->ky != y) ppu_getPixelForBgLayer(ppu, x, y, layer, false);
  return bc->pix[x & 7] | (bc->prio << 15);
}

// Per-line precomputation (eb-thor speed-up): each layer's pixels and every window mask
// for the whole line, so the per-pixel compositing loop only does lookups.
// A window edge the game had to stop at the screen's side (left 0 / right 255) on line y:
// where it would really be, carried on along its slope from the nearest lines where it is
// still on screen (lines above from this picture, lines below from the last one). With no
// such line it runs on past the side (a full-width band or tint).
int ppu_windowEdge(Ppu* ppu, int w, bool left, int y) {
  const uint8_t* cur = left ? ppu->winEdges[w][0] : ppu->winEdges[w][1];
  const uint8_t* prev = left ? ppu->winEdgesPrev[w][0] : ppu->winEdgesPrev[w][1];
  // [2]: the line had the window in use and not empty (left <= right); other lines say nothing
  const uint8_t* curOk = ppu->winEdges[w][2];
  const uint8_t* prevOk = ppu->winEdgesPrev[w][2];
  int bound = left ? 0 : 255, v = cur[y];
  if(v != bound) return v;
  #define CUR_EDGE(i) (curOk[i] && cur[i] != bound)
  #define PREV_EDGE(i) (prevOk[i] && prev[i] != bound)
  // A full line right next to lines with the edge on screen is really full: the PSI effects
  // hatch their shapes, every other line full.
  if((y > 1 && CUR_EDGE(y - 1)) || (y < 239 && PREV_EDGE(y + 1))) return left ? -10000 : 10000;
  // Lines below come from the last picture: only while it was cut off here too (the same
  // shape, a little bigger or smaller), not as an effect starts or changes shape.
  bool below = prevOk[y] && prev[y] == bound;
  for(int k = 1; k < 120; k++) {
    int yu = y - k, yd = y + k;
    const uint8_t* arr = NULL;
    const uint8_t* ok = NULL;
    int at = 0, dir = 0;
    if(yu >= 1 && CUR_EDGE(yu)) { arr = cur; ok = curOk; at = yu; dir = -1; }
    else if(below && yd <= 239 && PREV_EDGE(yd)) { arr = prev; ok = prevOk; at = yd; dir = 1; }
    if(!arr) continue;
    // The slope, over the next few lines further on that have the edge on screen (skipping
    // the hatch's full lines; edges also move in steps, the same for a line or two).
    int far = at;
    for(int j = 1, found = 0; j <= 24 && found < 8; j++) {
      int yy = at + dir * j;
      if(yy < 1 || yy > 239) break;
      if(ok[yy] && arr[yy] != bound) { far = yy; found++; }
    }
    int a = arr[at];
    double slope = far != at ? (double)(a - arr[far]) / (far > at ? far - at : at - far) : 0;   // per line, towards y
    int p = a + (int)(slope * k);
    // Run on to here, an edge that should still be well on screen is another shape's (the
    // wedges the effects open from the sides): this one reaches past the side, as drawn.
    if(left) return p < 0 ? p : p < 4 ? 0 : -10000;
    return p > 255 ? p : p > 251 ? 255 : 10000;
  }
  #undef CUR_EDGE
  #undef PREV_EDGE
  return left ? -10000 : 10000;
}

static bool ppu_windowTest(Ppu* ppu, int layer, int x, int l1, int r1, int l2, int r2) {
  WindowLayer* wl = &ppu->windowLayer[layer];
  bool t1 = x >= l1 && x <= r1, t2 = x >= l2 && x <= r2;
  if(wl->window1inversed) t1 = !t1;
  if(wl->window2inversed) t2 = !t2;
  if(wl->window1enabled && !wl->window2enabled) return t1;
  if(!wl->window1enabled && wl->window2enabled) return t2;
  switch(wl->maskLogic) {
    case 0: return t1 || t2;
    case 1: return t1 && t2;
    case 2: return t1 != t2;
    default: return t1 == t2;
  }
}

static void ppu_prepareLine(Ppu* ppu, int y) {
  int extra = ppu->wideExtra;
  if(y >= 1 && y <= 239) {   // this line's window edges, for ppu_windowEdge (unused: no edge)
    bool use1 = false, use2 = false;
    for(int l = 0; l < 6; l++) { use1 |= ppu->windowLayer[l].window1enabled; use2 |= ppu->windowLayer[l].window2enabled; }
    ppu->winEdges[0][0][y] = use1 ? ppu->window1left : 0; ppu->winEdges[0][1][y] = use1 ? ppu->window1right : 255;
    ppu->winEdges[1][0][y] = use2 ? ppu->window2left : 0; ppu->winEdges[1][1][y] = use2 ? ppu->window2right : 255;
    ppu->winEdges[0][2][y] = use1 && ppu->window1left <= ppu->window1right;
    ppu->winEdges[1][2][y] = use2 && ppu->window2left <= ppu->window2right;
  }
  int e1l = 0, e1r = 255, e2l = 0, e2r = 255;
  bool edgesDone = false;
  for(int l = 0; l < 6; l++) {
    WindowLayer* wl = &ppu->windowLayer[l];
    ppu->winAny[l] = wl->window1enabled || wl->window2enabled;
    if(!ppu->winAny[l]) continue;
    for(int x = 0; x < 256; x++) ppu->winLine[l][x + PPU_WIDE_MAX] = ppu_getWindowState(ppu, l, x);
    // The margins. Outside battles each takes its nearest real column. In battles the PSI
    // effects draw shapes (diamonds, wipes) bigger than the screen through the windows:
    // their edges run on into the margins along their slope, so the shape carries on
    // instead of its edge column smearing into flat bars across the sides.
    if(!ppu->wideWrap || y < 1 || y > 239) {
      for(int x = -extra; x < 0; x++) ppu->winLine[l][x + PPU_WIDE_MAX] = ppu->winLine[l][PPU_WIDE_MAX];
      for(int x = 256; x < 256 + extra; x++) ppu->winLine[l][x + PPU_WIDE_MAX] = ppu->winLine[l][PPU_WIDE_MAX + 255];
      continue;
    }
    if(!edgesDone) {
      edgesDone = true;
      if(ppu->window1left <= ppu->window1right) { e1l = ppu_windowEdge(ppu, 0, true, y); e1r = ppu_windowEdge(ppu, 0, false, y); }
      else { e1l = ppu->window1left; e1r = ppu->window1right; }
      if(ppu->window2left <= ppu->window2right) { e2l = ppu_windowEdge(ppu, 1, true, y); e2r = ppu_windowEdge(ppu, 1, false, y); }
      else { e2l = ppu->window2left; e2r = ppu->window2right; }
    }
    for(int x = -extra; x < 0; x++) ppu->winLine[l][x + PPU_WIDE_MAX] = ppu_windowTest(ppu, l, x, e1l, e1r, e2l, e2r);
    for(int x = 256; x < 256 + extra; x++) ppu->winLine[l][x + PPU_WIDE_MAX] = ppu_windowTest(ppu, l, x, e1l, e1r, e2l, e2r);
  }
  int m = ppu->mode;
  bool simpleMode = m == 0 || m == 1 || m == 3;
  int layers = m == 0 ? 4 : m == 1 ? 3 : 2;
  ppu->lineFast = simpleMode;
  if(simpleMode) {   // the layer lists ppu_getPixelFast walks (registers hold still for the whole line)
    int actMode = m == 1 && ppu->bg3priority ? 8 : m;
    for(int s = 0; s < 2; s++) {
      int k = 0;
      for(int i = 0; i < layerCountPerMode[actMode]; i++) {
        int cl = layersPerMode[actMode][i];
        Layer* lr = &ppu->layer[cl];
        if(!(s ? lr->subScreenEnabled : lr->mainScreenEnabled)) continue;
        ppu->fastLayer[s][k] = cl;
        ppu->fastPrio[s][k] = prioritysPerMode[actMode][i];
        ppu->fastWin[s][k] = (s ? lr->subScreenWindowed : lr->mainScreenWindowed) && ppu->winAny[cl];
        k++;
      }
      ppu->fastN[s] = k;
    }
    ppu->fastDirect = ppu->directColor;
  }
  for(int l = 0; l < 4; l++) {
    BgLayer* bl = &ppu->bgLayer[l];
    ppu->bgLineOk[l] = simpleMode && l < layers && !(bl->mosaicEnabled && ppu->mosaicSize > 1) &&
      (ppu->layer[l].mainScreenEnabled || ppu->layer[l].subScreenEnabled);
    if(!ppu->bgLineOk[l]) {
      // a layer this mode draws that is enabled but not buffered (mosaic) needs the slow path
      if(l < layers && (ppu->layer[l].mainScreenEnabled || ppu->layer[l].subScreenEnabled)) ppu->lineFast = false;
      continue;
    }
    int hs = bl->hScroll;
    int ly = (y + bl->vScroll) & 0x3ff;
    uint16_t* out = ppu->bgLine[l] + PPU_WIDE_MAX;
    for(int x = -extra; x < 256 + extra; x++) {
      if((x < 0 || x > 255) && !bl->tilemapWider && !(ppu->wideWrap & (1 << l))) { out[x] = 0; continue; }
      if(l == ppu->textLayer && ppu->bg3Mask && x >= ppu->bg3MaskX0 && x < ppu->bg3MaskX1 &&
         y - 1 >= ppu->bg3MaskY0 && y - 1 < ppu->bg3MaskY1) { out[x] = 0; continue; }
      // cells of the tilemap itself (scroll included), so a hidden window's cells line up exactly
      if(l == ppu->textLayer && ppu->bg3CellMaskOn && x >= 0 && x < 256 &&
         ppu->bg3CellMask[((ly >> 3) & 31) * 32 + (((x + hs) >> 3) & 31)]) { out[x] = 0; continue; }
      out[x] = (uint16_t)ppu_bgFetch(ppu, (x + hs) & 0x3ff, ly, l);
    }
  }
}

static int ppu_getPixelForBgLayerUncached(Ppu* ppu, int x, int y, int layer, bool priority) {
  // figure out address of tilemap word and read it
  bool wideTiles = ppu->bgLayer[layer].bigTiles || ppu->mode == 5 || ppu->mode == 6;
  int tileBitsX = wideTiles ? 4 : 3;
  int tileHighBitX = wideTiles ? 0x200 : 0x100;
  int tileBitsY = ppu->bgLayer[layer].bigTiles ? 4 : 3;
  int tileHighBitY = ppu->bgLayer[layer].bigTiles ? 0x200 : 0x100;
  uint16_t tilemapAdr = ppu->bgLayer[layer].tilemapAdr + (((y >> tileBitsY) & 0x1f) << 5 | ((x >> tileBitsX) & 0x1f));
  if((x & tileHighBitX) && ppu->bgLayer[layer].tilemapWider) tilemapAdr += 0x400;
  if((y & tileHighBitY) && ppu->bgLayer[layer].tilemapHigher) tilemapAdr += ppu->bgLayer[layer].tilemapWider ? 0x800 : 0x400;
  uint16_t tile = ppu->vram[tilemapAdr & 0x7fff];
  if(layer == ppu->textLayer && ppu->bg3CellMaskOn) {   // eb-thor: a tile swapped in (see bg3CellSwap)
    uint16_t sw = ppu->bg3CellSwap[((y >> 3) & 31) * 32 + ((x >> 3) & 31)];
    if(sw) tile = sw;
  }
  // check priority, get palette
  if(((bool) (tile & 0x2000)) != priority) return -1; // wrong priority (caller tries the other)
  int paletteNum = (tile & 0x1c00) >> 10;
  // figure out position within tile
  int row = (tile & 0x8000) ? 7 - (y & 0x7) : (y & 0x7);
  int col = (tile & 0x4000) ? (x & 0x7) : 7 - (x & 0x7);
  int tileNum = tile & 0x3ff;
  if(wideTiles) {
    // if unflipped right half of tile, or flipped left half of tile
    if(((bool) (x & 8)) ^ ((bool) (tile & 0x4000))) tileNum += 1;
  }
  if(ppu->bgLayer[layer].bigTiles) {
    // if unflipped bottom half of tile, or flipped upper half of tile
    if(((bool) (y & 8)) ^ ((bool) (tile & 0x8000))) tileNum += 0x10;
  }
  // read tiledata, ajust palette for mode 0
  int bitDepth = bitDepthsPerMode[ppu->mode][layer];
  if(ppu->mode == 0) paletteNum += 8 * layer;
  // plane 1 (always)
  int paletteSize = 4;
  uint16_t plane1 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + row) & 0x7fff];
  int pixel = (plane1 >> col) & 1;
  pixel |= ((plane1 >> (8 + col)) & 1) << 1;
  // plane 2 (for 4bpp, 8bpp)
  if(bitDepth > 2) {
    paletteSize = 16;
    uint16_t plane2 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + 8 + row) & 0x7fff];
    pixel |= ((plane2 >> col) & 1) << 2;
    pixel |= ((plane2 >> (8 + col)) & 1) << 3;
  }
  // plane 3 & 4 (for 8bpp)
  if(bitDepth > 4) {
    paletteSize = 256;
    uint16_t plane3 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + 16 + row) & 0x7fff];
    pixel |= ((plane3 >> col) & 1) << 4;
    pixel |= ((plane3 >> (8 + col)) & 1) << 5;
    uint16_t plane4 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + 24 + row) & 0x7fff];
    pixel |= ((plane4 >> col) & 1) << 6;
    pixel |= ((plane4 >> (8 + col)) & 1) << 7;
  }
  // return cgram index, or 0 if transparent, palette number in bits 10-8 for 8-color layers
  return pixel == 0 ? 0 : paletteSize * paletteNum + pixel;
}

static void ppu_calculateMode7Starts(Ppu* ppu, int y) {
  // expand 13-bit values to signed values
  int hScroll = ((int16_t) (ppu->m7matrix[6] << 3)) >> 3;
  int vScroll = ((int16_t) (ppu->m7matrix[7] << 3)) >> 3;
  int xCenter = ((int16_t) (ppu->m7matrix[4] << 3)) >> 3;
  int yCenter = ((int16_t) (ppu->m7matrix[5] << 3)) >> 3;
  // do calculation
  int clippedH = hScroll - xCenter;
  int clippedV = vScroll - yCenter;
  clippedH = (clippedH & 0x2000) ? (clippedH | ~1023) : (clippedH & 1023);
  clippedV = (clippedV & 0x2000) ? (clippedV | ~1023) : (clippedV & 1023);
  if(ppu->bgLayer[0].mosaicEnabled && ppu->mosaicSize > 1) {
    y -= (y - ppu->mosaicStartLine) % ppu->mosaicSize;
  }
  uint8_t ry = ppu->m7yFlip ? 255 - y : y;
  ppu->m7startX = (
    ((ppu->m7matrix[0] * clippedH) & ~63) +
    ((ppu->m7matrix[1] * ry) & ~63) +
    ((ppu->m7matrix[1] * clippedV) & ~63) +
    (xCenter << 8)
  );
  ppu->m7startY = (
    ((ppu->m7matrix[2] * clippedH) & ~63) +
    ((ppu->m7matrix[3] * ry) & ~63) +
    ((ppu->m7matrix[3] * clippedV) & ~63) +
    (yCenter << 8)
  );
}

static int ppu_getPixelForMode7(Ppu* ppu, int x, int layer, bool priority) {
  uint8_t rx = ppu->m7xFlip ? 255 - x : x;
  int xPos = (ppu->m7startX + ppu->m7matrix[0] * rx) >> 8;
  int yPos = (ppu->m7startY + ppu->m7matrix[2] * rx) >> 8;
  bool outsideMap = xPos < 0 || xPos >= 1024 || yPos < 0 || yPos >= 1024;
  xPos &= 0x3ff;
  yPos &= 0x3ff;
  if(!ppu->m7largeField) outsideMap = false;
  uint8_t tile = outsideMap ? 0 : ppu->vram[(yPos >> 3) * 128 + (xPos >> 3)] & 0xff;
  uint8_t pixel = outsideMap && !ppu->m7charFill ? 0 : ppu->vram[tile * 64 + (yPos & 7) * 8 + (xPos & 7)] >> 8;
  if(layer == 1) {
    if(((bool) (pixel & 0x80)) != priority) return 0;
    return pixel & 0x7f;
  }
  return pixel;
}

// The window state at column x, the SNES way: a column outside 0..255 (the widescreen
// margins) is outside every window. ppu_prepareLine decides what the margins really get.
static bool ppu_getWindowState(Ppu* ppu, int layer, int x) {
  if(!ppu->windowLayer[layer].window1enabled && !ppu->windowLayer[layer].window2enabled) {
    return false;
  }
  if(ppu->windowLayer[layer].window1enabled && !ppu->windowLayer[layer].window2enabled) {
    bool test = x >= ppu->window1left && x <= ppu->window1right;
    return ppu->windowLayer[layer].window1inversed ? !test : test;
  }
  if(!ppu->windowLayer[layer].window1enabled && ppu->windowLayer[layer].window2enabled) {
    bool test = x >= ppu->window2left && x <= ppu->window2right;
    return ppu->windowLayer[layer].window2inversed ? !test : test;
  }
  bool test1 = x >= ppu->window1left && x <= ppu->window1right;
  bool test2 = x >= ppu->window2left && x <= ppu->window2right;
  if(ppu->windowLayer[layer].window1inversed) test1 = !test1;
  if(ppu->windowLayer[layer].window2inversed) test2 = !test2;
  switch(ppu->windowLayer[layer].maskLogic) {
    case 0: return test1 || test2;
    case 1: return test1 && test2;
    case 2: return test1 != test2;
    case 3: return test1 == test2;
  }
  return false;
}

static void ppu_evaluateSprites(Ppu* ppu, int line) {
  // TODO: rectangular sprites, wierdness with sprites at -256
  uint8_t index = ppu->objPriority ? (ppu->oamAdr & 0xfe) : 0;
  int spritesFound = 0;
  int tilesFound = 0;
  uint8_t foundSprites[32] = {};
  // iterate over oam to find sprites in range
  for(int i = 0; i < 128; i++) {
    uint8_t y = ppu->oam[index] >> 8;
    // check if the sprite is on this line and get the sprite size
    uint8_t row = line - y;
    int spriteSize = spriteSizes[ppu->objSize][(ppu->highOam[index >> 3] >> ((index & 7) + 1)) & 1];
    int spriteHeight = ppu->objInterlace ? spriteSize / 2 : spriteSize;
    if(row < spriteHeight) {
      // in y-range, get the x location, using the high bit as well
      int x = ppu->oam[index] & 0xff;
      x |= ((ppu->highOam[index >> 3] >> (index & 7)) & 1) << 8;
      if(x > 255 + ppu->wideExtra) x -= 512;
      // if in x-range, record
      if(x > -spriteSize - ppu->wideExtra) {
        // break if we found 32 sprites already
        spritesFound++;
        if(spritesFound > 32) {
          ppu->rangeOver = true;
          spritesFound = 32;
          break;
        }
        foundSprites[spritesFound - 1] = index;
      }
    }
    index += 2;
  }
  // iterate over found sprites backwards to fetch max 34 tile slivers
  for(int i = spritesFound; i > 0; i--) {
    index = foundSprites[i - 1];
    uint8_t y = ppu->oam[index] >> 8;
    uint8_t row = line - y;
    int spriteSize = spriteSizes[ppu->objSize][(ppu->highOam[index >> 3] >> ((index & 7) + 1)) & 1];
    int x = ppu->oam[index] & 0xff;
    x |= ((ppu->highOam[index >> 3] >> (index & 7)) & 1) << 8;
    if(x > 255 + ppu->wideExtra) x -= 512;
    if(x > -spriteSize - ppu->wideExtra) {
      // update row according to obj-interlace
      if(ppu->objInterlace) row = row * 2 + (ppu->evenFrame ? 0 : 1);
      // get some data for the sprite and y-flip row if needed
      int tile = ppu->oam[index + 1] & 0xff;
      int palette = (ppu->oam[index + 1] & 0xe00) >> 9;
      bool hFlipped = ppu->oam[index + 1] & 0x4000;
      if(ppu->oam[index + 1] & 0x8000) row = spriteSize - 1 - row;
      if(ppu->sprCx[index >> 1] == -1000) {
        int cy = y + (ppu->objInterlace ? spriteSize / 2 : spriteSize) / 2;
        if(cy > 239) cy -= 256;
        ppu->sprCx[index >> 1] = x + spriteSize / 2;
        ppu->sprCy[index >> 1] = cy;
      }
      // fetch all tiles in x-range
      for(int col = 0; col < spriteSize; col += 8) {
        if(col + x > -8 - ppu->wideExtra && col + x < 256 + ppu->wideExtra) {
          // break if we found > 34 8*1 slivers already (limit lifted for the wider line)
          tilesFound++;
          if(tilesFound > (ppu->wideExtra ? 60 : 34)) {
            ppu->timeOver = true;
            break;
          }
          // figure out which tile this uses, looping within 16x16 pages, and get it's data
          int usedCol = hFlipped ? spriteSize - 1 - col : col;
          uint8_t usedTile = (((tile >> 4) + (row / 8)) << 4) | (((tile & 0xf) + (usedCol / 8)) & 0xf);
          uint16_t objAdr = (ppu->oam[index + 1] & 0x100) ? ppu->objTileAdr2 : ppu->objTileAdr1;
          uint16_t plane1 = ppu->vram[(objAdr + usedTile * 16 + (row & 0x7)) & 0x7fff];
          uint16_t plane2 = ppu->vram[(objAdr + usedTile * 16 + 8 + (row & 0x7)) & 0x7fff];
          // go over each pixel
          for(int px = 0; px < 8; px++) {
            int shift = hFlipped ? px : 7 - px;
            int pixel = (plane1 >> shift) & 1;
            pixel |= ((plane1 >> (8 + shift)) & 1) << 1;
            pixel |= ((plane2 >> shift) & 1) << 2;
            pixel |= ((plane2 >> (8 + shift)) & 1) << 3;
            // draw it in the buffer if there is a pixel here
            int screenCol = col + x + px;
            if(pixel > 0 && screenCol >= -PPU_WIDE_MAX && screenCol < 256 + PPU_WIDE_MAX) {
              ppu->wideObjPixel[screenCol + PPU_WIDE_MAX] = 0x80 + 16 * palette + pixel;
              ppu->wideObjPriority[screenCol + PPU_WIDE_MAX] = (ppu->oam[index + 1] & 0x3000) >> 12;
              ppu->wideObjIndex[screenCol + PPU_WIDE_MAX] = index >> 1;
            }
          }
        }
      }
      if(tilesFound > (ppu->wideExtra ? 60 : 34)) break; // break out of sprite-loop if max tiles found
    }
  }
}

static uint16_t ppu_getVramRemap(Ppu* ppu) {
  uint16_t adr = ppu->vramPointer;
  switch(ppu->vramRemapMode) {
    case 0: return adr;
    case 1: return (adr & 0xff00) | ((adr & 0xe0) >> 5) | ((adr & 0x1f) << 3);
    case 2: return (adr & 0xfe00) | ((adr & 0x1c0) >> 6) | ((adr & 0x3f) << 3);
    case 3: return (adr & 0xfc00) | ((adr & 0x380) >> 7) | ((adr & 0x7f) << 3);
  }
  return adr;
}

uint8_t ppu_read(Ppu* ppu, uint8_t adr) {
  switch(adr) {
    case 0x04: case 0x14: case 0x24:
    case 0x05: case 0x15: case 0x25:
    case 0x06: case 0x16: case 0x26:
    case 0x08: case 0x18: case 0x28:
    case 0x09: case 0x19: case 0x29:
    case 0x0a: case 0x1a: case 0x2a: {
      return ppu->ppu1openBus;
    }
    case 0x34:
    case 0x35:
    case 0x36: {
      int result = ppu->m7matrix[0] * (ppu->m7matrix[1] >> 8);
      ppu->ppu1openBus = (result >> (8 * (adr - 0x34))) & 0xff;
      return ppu->ppu1openBus;
    }
    case 0x37: {
      // TODO: only when ppulatch is set
      ppu->hCount = ppu->snes->hPos / 4;
      ppu->vCount = ppu->snes->vPos;
      ppu->countersLatched = true;
      return ppu->snes->openBus;
    }
    case 0x38: {
      uint8_t ret = 0;
      if(ppu->oamInHigh) {
        ret = ppu->highOam[((ppu->oamAdr & 0xf) << 1) | ppu->oamSecondWrite];
        if(ppu->oamSecondWrite) {
          ppu->oamAdr++;
          if(ppu->oamAdr == 0) ppu->oamInHigh = false;
        }
      } else {
        if(!ppu->oamSecondWrite) {
          ret = ppu->oam[ppu->oamAdr] & 0xff;
        } else {
          ret = ppu->oam[ppu->oamAdr++] >> 8;
          if(ppu->oamAdr == 0) ppu->oamInHigh = true;
        }
      }
      ppu->oamSecondWrite = !ppu->oamSecondWrite;
      ppu->ppu1openBus = ret;
      return ret;
    }
    case 0x39: {
      uint16_t val = ppu->vramReadBuffer;
      if(!ppu->vramIncrementOnHigh) {
        ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
        ppu->vramPointer += ppu->vramIncrement;
      }
      ppu->ppu1openBus = val & 0xff;
      return val & 0xff;
    }
    case 0x3a: {
      uint16_t val = ppu->vramReadBuffer;
      if(ppu->vramIncrementOnHigh) {
        ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
        ppu->vramPointer += ppu->vramIncrement;
      }
      ppu->ppu1openBus = val >> 8;
      return val >> 8;
    }
    case 0x3b: {
      uint8_t ret = 0;
      if(!ppu->cgramSecondWrite) {
        ret = ppu->cgram[ppu->cgramPointer] & 0xff;
      } else {
        ret = ((ppu->cgram[ppu->cgramPointer++] >> 8) & 0x7f) | (ppu->ppu2openBus & 0x80);
      }
      ppu->cgramSecondWrite = !ppu->cgramSecondWrite;
      ppu->ppu2openBus = ret;
      return ret;
    }
    case 0x3c: {
      uint8_t val = 0;
      if(ppu->hCountSecond) {
        val = ((ppu->hCount >> 8) & 1) | (ppu->ppu2openBus & 0xfe);
      } else {
        val = ppu->hCount & 0xff;
      }
      ppu->hCountSecond = !ppu->hCountSecond;
      ppu->ppu2openBus = val;
      return val;
    }
    case 0x3d: {
      uint8_t val = 0;
      if(ppu->vCountSecond) {
        val = ((ppu->vCount >> 8) & 1) | (ppu->ppu2openBus & 0xfe);
      } else {
        val = ppu->vCount & 0xff;
      }
      ppu->vCountSecond = !ppu->vCountSecond;
      ppu->ppu2openBus = val;
      return val;
    }
    case 0x3e: {
      uint8_t val = 0x1; // ppu1 version (4 bit)
      val |= ppu->ppu1openBus & 0x10;
      val |= ppu->rangeOver << 6;
      val |= ppu->timeOver << 7;
      ppu->ppu1openBus = val;
      return val;
    }
    case 0x3f: {
      uint8_t val = 0x3; // ppu2 version (4 bit)
      val |= ppu->snes->palTiming << 4; // ntsc/pal
      val |= ppu->ppu2openBus & 0x20;
      val |= ppu->countersLatched << 6;
      val |= ppu->evenFrame << 7;
      ppu->countersLatched = false; // TODO: only when ppulatch is set
      ppu->hCountSecond = false;
      ppu->vCountSecond = false;
      ppu->ppu2openBus = val;
      return val;
    }
    default: {
      return ppu->snes->openBus;
    }
  }
}

void ppu_write(Ppu* ppu, uint8_t adr, uint8_t val) {
  switch(adr) {
    case 0x00: {
      // TODO: oam address reset when written on first line of vblank, (and when forced blank is disabled?)
      ppu->brightness = val & 0xf;
      ppu->forcedBlank = val & 0x80;
      break;
    }
    case 0x01: {
      ppu->objSize = val >> 5;
      ppu->objTileAdr1 = (val & 7) << 13;
      ppu->objTileAdr2 = ppu->objTileAdr1 + (((val & 0x18) + 8) << 9);
      break;
    }
    case 0x02: {
      ppu->oamAdr = val;
      ppu->oamAdrWritten = ppu->oamAdr;
      ppu->oamInHigh = ppu->oamInHighWritten;
      ppu->oamSecondWrite = false;
      break;
    }
    case 0x03: {
      ppu->objPriority = val & 0x80;
      ppu->oamInHigh = val & 1;
      ppu->oamInHighWritten = ppu->oamInHigh;
      ppu->oamAdr = ppu->oamAdrWritten;
      ppu->oamSecondWrite = false;
      break;
    }
    case 0x04: {
      if(ppu->oamInHigh) {
        ppu->highOam[((ppu->oamAdr & 0xf) << 1) | ppu->oamSecondWrite] = val;
        if(ppu->oamSecondWrite) {
          ppu->oamAdr++;
          if(ppu->oamAdr == 0) ppu->oamInHigh = false;
        }
      } else {
        if(!ppu->oamSecondWrite) {
          ppu->oamBuffer = val;
        } else {
          ppu->oam[ppu->oamAdr++] = (val << 8) | ppu->oamBuffer;
          if(ppu->oamAdr == 0) ppu->oamInHigh = true;
        }
      }
      ppu->oamSecondWrite = !ppu->oamSecondWrite;
      break;
    }
    case 0x05: {
      ppu->mode = val & 0x7;
      ppu->bg3priority = val & 0x8;
      ppu->bgLayer[0].bigTiles = val & 0x10;
      ppu->bgLayer[1].bigTiles = val & 0x20;
      ppu->bgLayer[2].bigTiles = val & 0x40;
      ppu->bgLayer[3].bigTiles = val & 0x80;
      break;
    }
    case 0x06: {
      // TODO: mosaic line reset specifics
      ppu->bgLayer[0].mosaicEnabled = val & 0x1;
      ppu->bgLayer[1].mosaicEnabled = val & 0x2;
      ppu->bgLayer[2].mosaicEnabled = val & 0x4;
      ppu->bgLayer[3].mosaicEnabled = val & 0x8;
      ppu->mosaicSize = (val >> 4) + 1;
      ppu->mosaicStartLine = ppu->snes->vPos;
      break;
    }
    case 0x07:
    case 0x08:
    case 0x09:
    case 0x0a: {
      ppu->bgLayer[adr - 7].tilemapWider = val & 0x1;
      ppu->bgLayer[adr - 7].tilemapHigher = val & 0x2;
      ppu->bgLayer[adr - 7].tilemapAdr = (val & 0xfc) << 8;
      break;
    }
    case 0x0b: {
      ppu->bgLayer[0].tileAdr = (val & 0xf) << 12;
      ppu->bgLayer[1].tileAdr = (val & 0xf0) << 8;
      break;
    }
    case 0x0c: {
      ppu->bgLayer[2].tileAdr = (val & 0xf) << 12;
      ppu->bgLayer[3].tileAdr = (val & 0xf0) << 8;
      break;
    }
    case 0x0d: {
      ppu->m7matrix[6] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      // fallthrough to normal layer BG-HOFS
    }
    case 0x0f:
    case 0x11:
    case 0x13: {
      ppu->bgLayer[(adr - 0xd) / 2].hScroll = ((val << 8) | (ppu->scrollPrev & 0xf8) | (ppu->scrollPrev2 & 0x7)) & 0x3ff;
      ppu->scrollPrev = val;
      ppu->scrollPrev2 = val;
      break;
    }
    case 0x0e: {
      ppu->m7matrix[7] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      // fallthrough to normal layer BG-VOFS
    }
    case 0x10:
    case 0x12:
    case 0x14: {
      ppu->bgLayer[(adr - 0xe) / 2].vScroll = ((val << 8) | ppu->scrollPrev) & 0x3ff;
      ppu->scrollPrev = val;
      break;
    }
    case 0x15: {
      if((val & 3) == 0) {
        ppu->vramIncrement = 1;
      } else if((val & 3) == 1) {
        ppu->vramIncrement = 32;
      } else {
        ppu->vramIncrement = 128;
      }
      ppu->vramRemapMode = (val & 0xc) >> 2;
      ppu->vramIncrementOnHigh = val & 0x80;
      break;
    }
    case 0x16: {
      ppu->vramPointer = (ppu->vramPointer & 0xff00) | val;
      ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
      break;
    }
    case 0x17: {
      ppu->vramPointer = (ppu->vramPointer & 0x00ff) | (val << 8);
      ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
      break;
    }
    case 0x18: {
      // TODO: vram access during rendering (also cgram and oam)
      uint16_t vramAdr = ppu_getVramRemap(ppu);
      ppu->vram[vramAdr & 0x7fff] = (ppu->vram[vramAdr & 0x7fff] & 0xff00) | val;
      ppu->bgCacheGen++;
      if(!ppu->vramIncrementOnHigh) ppu->vramPointer += ppu->vramIncrement;
      break;
    }
    case 0x19: {
      uint16_t vramAdr = ppu_getVramRemap(ppu);
      ppu->vram[vramAdr & 0x7fff] = (ppu->vram[vramAdr & 0x7fff] & 0x00ff) | (val << 8);
      ppu->bgCacheGen++;
      if(ppu->vramIncrementOnHigh) ppu->vramPointer += ppu->vramIncrement;
      break;
    }
    case 0x1a: {
      ppu->m7largeField = val & 0x80;
      ppu->m7charFill = val & 0x40;
      ppu->m7yFlip = val & 0x2;
      ppu->m7xFlip = val & 0x1;
      break;
    }
    case 0x1b:
    case 0x1c:
    case 0x1d:
    case 0x1e: {
      ppu->m7matrix[adr - 0x1b] = (val << 8) | ppu->m7prev;
      ppu->m7prev = val;
      break;
    }
    case 0x1f:
    case 0x20: {
      ppu->m7matrix[adr - 0x1b] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      break;
    }
    case 0x21: {
      ppu->cgramPointer = val;
      ppu->cgramSecondWrite = false;
      break;
    }
    case 0x22: {
      if(!ppu->cgramSecondWrite) {
        ppu->cgramBuffer = val;
      } else {
        ppu->cgram[ppu->cgramPointer++] = (val << 8) | ppu->cgramBuffer;
      }
      ppu->cgramSecondWrite = !ppu->cgramSecondWrite;
      break;
    }
    case 0x23:
    case 0x24:
    case 0x25: {
      ppu->windowLayer[(adr - 0x23) * 2].window1inversed = val & 0x1;
      ppu->windowLayer[(adr - 0x23) * 2].window1enabled = val & 0x2;
      ppu->windowLayer[(adr - 0x23) * 2].window2inversed = val & 0x4;
      ppu->windowLayer[(adr - 0x23) * 2].window2enabled = val & 0x8;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window1inversed = val & 0x10;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window1enabled = val & 0x20;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window2inversed = val & 0x40;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window2enabled = val & 0x80;
      break;
    }
    case 0x26: {
      ppu->window1left = val;
      break;
    }
    case 0x27: {
      ppu->window1right = val;
      break;
    }
    case 0x28: {
      ppu->window2left = val;
      break;
    }
    case 0x29: {
      ppu->window2right = val;
      break;
    }
    case 0x2a: {
      ppu->windowLayer[0].maskLogic = val & 0x3;
      ppu->windowLayer[1].maskLogic = (val >> 2) & 0x3;
      ppu->windowLayer[2].maskLogic = (val >> 4) & 0x3;
      ppu->windowLayer[3].maskLogic = (val >> 6) & 0x3;
      break;
    }
    case 0x2b: {
      ppu->windowLayer[4].maskLogic = val & 0x3;
      ppu->windowLayer[5].maskLogic = (val >> 2) & 0x3;
      break;
    }
    case 0x2c: {
      ppu->layer[0].mainScreenEnabled = val & 0x1;
      ppu->layer[1].mainScreenEnabled = val & 0x2;
      ppu->layer[2].mainScreenEnabled = val & 0x4;
      ppu->layer[3].mainScreenEnabled = val & 0x8;
      ppu->layer[4].mainScreenEnabled = val & 0x10;
      break;
    }
    case 0x2d: {
      ppu->layer[0].subScreenEnabled = val & 0x1;
      ppu->layer[1].subScreenEnabled = val & 0x2;
      ppu->layer[2].subScreenEnabled = val & 0x4;
      ppu->layer[3].subScreenEnabled = val & 0x8;
      ppu->layer[4].subScreenEnabled = val & 0x10;
      break;
    }
    case 0x2e: {
      ppu->layer[0].mainScreenWindowed = val & 0x1;
      ppu->layer[1].mainScreenWindowed = val & 0x2;
      ppu->layer[2].mainScreenWindowed = val & 0x4;
      ppu->layer[3].mainScreenWindowed = val & 0x8;
      ppu->layer[4].mainScreenWindowed = val & 0x10;
      break;
    }
    case 0x2f: {
      ppu->layer[0].subScreenWindowed = val & 0x1;
      ppu->layer[1].subScreenWindowed = val & 0x2;
      ppu->layer[2].subScreenWindowed = val & 0x4;
      ppu->layer[3].subScreenWindowed = val & 0x8;
      ppu->layer[4].subScreenWindowed = val & 0x10;
      break;
    }
    case 0x30: {
      ppu->directColor = val & 0x1;
      ppu->addSubscreen = val & 0x2;
      ppu->preventMathMode = (val & 0x30) >> 4;
      ppu->clipMode = (val & 0xc0) >> 6;
      break;
    }
    case 0x31: {
      ppu->subtractColor = val & 0x80;
      ppu->halfColor = val & 0x40;
      for(int i = 0; i < 6; i++) {
        ppu->mathEnabled[i] = val & (1 << i);
      }
      break;
    }
    case 0x32: {
      if(val & 0x80) ppu->fixedColorB = val & 0x1f;
      if(val & 0x40) ppu->fixedColorG = val & 0x1f;
      if(val & 0x20) ppu->fixedColorR = val & 0x1f;
      break;
    }
    case 0x33: {
      ppu->interlace = val & 0x1;
      ppu->objInterlace = val & 0x2;
      ppu->overscan = val & 0x4;
      ppu->pseudoHires = val & 0x8;
      ppu->m7extBg = val & 0x40;
      break;
    }
    default: {
      break;
    }
  }
}

void ppu_putPixels(Ppu* ppu, uint8_t* pixels) {
  for(int y = 0; y < (ppu->frameOverscan ? 239 : 224); y++) {
    int dest = y * 2 + (ppu->frameOverscan ? 2 : 16);
    int y1 = y, y2 = y + 239;
    if(!ppu->frameInterlace) {
      y1 = y + (ppu->evenFrame ? 0 : 239);
      y2 = y1;
    }
    memcpy(pixels + (dest * 2048), &ppu->pixelBuffer[y1 * 2048], 2048);
    memcpy(pixels + ((dest + 1) * 2048), &ppu->pixelBuffer[y2 * 2048], 2048);
  }
  // clear top 2 lines, and following 14 and last 16 lines if not overscanning
  memset(pixels, 0, 2048 * 2);
  if(!ppu->frameOverscan) {
    memset(pixels + (2 * 2048), 0, 2048 * 14);
    memset(pixels + (464 * 2048), 0, 2048 * 16);
  }
}

// Renders only BG1 and BG2 (the game's map layers) at a grid of screen points:
// columns x0 + c*step and rows y0 + r*step (0-based), cols x rows of them, into out
// (0x00RRGGBB). No sprites, no BG3 text windows, no colour math. Used to build the
// explored-area map, which only keeps every few pixels, so only those are drawn.
void ppu_renderMapLayers(Ppu* ppu, uint32_t* out, int x0, int y0, int step, int cols, int rows) {
  int actMode = ppu->mode == 1 && ppu->bg3priority ? 8 : ppu->mode;
  for(int r = 0; r < rows; r++) {
    int y = y0 + r * step + 1;   // PPU lines start at 1
    for(int i = 0; i < cols; i++) {
      int x = x0 + i * step, pixel = 0;
      for(int l = 0; l < layerCountPerMode[actMode]; l++) {
        int curLayer = layersPerMode[actMode][l];
        if(curLayer >= 2 || !ppu->layer[curLayer].mainScreenEnabled) continue;
        pixel = ppu_getPixelForBgLayer(ppu, (x + ppu->bgLayer[curLayer].hScroll) & 0x3ff,
                                       (y + ppu->bgLayer[curLayer].vScroll) & 0x3ff, curLayer,
                                       prioritysPerMode[actMode][l]);
        if(pixel > 0) break;
      }
      uint16_t c = ppu->cgram[pixel & 0xff];
      int rr = c & 0x1f, g = (c >> 5) & 0x1f, b = (c >> 10) & 0x1f;
      out[r * cols + i] = ((rr << 3 | rr >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
    }
  }
}