package com.starry.menu.ui.draw;

import android.graphics.Bitmap;

/** Supplies a downscaled capture of whatever sits behind the glass panel. */
public interface BackdropSource {
    Bitmap capture(int targetWidth, int targetHeight);
}
