package com.starry.menu.ui.draw;

import android.graphics.Bitmap;

/** Small stack-blur used on downscaled backdrop captures. */
public final class BlurEngine {
    private BlurEngine() {
    }

    public static Bitmap blur(Bitmap source, int radius) {
        if (source == null) return null;
        int w = source.getWidth();
        int h = source.getHeight();
        if (w < 2 || h < 2) return source;
        int r = Math.max(1, radius);
        Bitmap output = source.copy(Bitmap.Config.ARGB_8888, true);
        if (output == null) return source;
        int[] pixels = new int[w * h];
        output.getPixels(pixels, 0, w, 0, 0, w, h);
        int[] temp = new int[w * h];
        for (int pass = 0; pass < 3; pass++) {
            boxBlurHorizontal(pixels, temp, w, h, r);
            boxBlurVertical(temp, pixels, w, h, r);
        }
        output.setPixels(pixels, 0, w, 0, 0, w, h);
        return output;
    }

    private static void boxBlurHorizontal(int[] src, int[] dst, int w, int h, int r) {
        int window = r * 2 + 1;
        for (int y = 0; y < h; y++) {
            int row = y * w;
            int a = 0, rr = 0, gg = 0, bb = 0;
            for (int x = -r; x <= r; x++) {
                int c = src[row + clamp(x, 0, w - 1)];
                a += (c >>> 24) & 0xFF;
                rr += (c >> 16) & 0xFF;
                gg += (c >> 8) & 0xFF;
                bb += c & 0xFF;
            }
            for (int x = 0; x < w; x++) {
                dst[row + x] = ((a / window) << 24) | ((rr / window) << 16) | ((gg / window) << 8) | (bb / window);
                int out = src[row + clamp(x - r, 0, w - 1)];
                int in = src[row + clamp(x + r + 1, 0, w - 1)];
                a += ((in >>> 24) & 0xFF) - ((out >>> 24) & 0xFF);
                rr += ((in >> 16) & 0xFF) - ((out >> 16) & 0xFF);
                gg += ((in >> 8) & 0xFF) - ((out >> 8) & 0xFF);
                bb += (in & 0xFF) - (out & 0xFF);
            }
        }
    }

    private static void boxBlurVertical(int[] src, int[] dst, int w, int h, int r) {
        int window = r * 2 + 1;
        for (int x = 0; x < w; x++) {
            int a = 0, rr = 0, gg = 0, bb = 0;
            for (int y = -r; y <= r; y++) {
                int c = src[clamp(y, 0, h - 1) * w + x];
                a += (c >>> 24) & 0xFF;
                rr += (c >> 16) & 0xFF;
                gg += (c >> 8) & 0xFF;
                bb += c & 0xFF;
            }
            for (int y = 0; y < h; y++) {
                dst[y * w + x] = ((a / window) << 24) | ((rr / window) << 16) | ((gg / window) << 8) | (bb / window);
                int out = src[clamp(y - r, 0, h - 1) * w + x];
                int in = src[clamp(y + r + 1, 0, h - 1) * w + x];
                a += ((in >>> 24) & 0xFF) - ((out >>> 24) & 0xFF);
                rr += ((in >> 16) & 0xFF) - ((out >> 16) & 0xFF);
                gg += ((in >> 8) & 0xFF) - ((out >> 8) & 0xFF);
                bb += (in & 0xFF) - (out & 0xFF);
            }
        }
    }

    private static int clamp(int value, int min, int max) {
        return value < min ? min : (value > max ? max : value);
    }
}
