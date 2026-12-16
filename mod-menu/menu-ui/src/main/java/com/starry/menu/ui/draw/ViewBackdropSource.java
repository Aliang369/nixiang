package com.starry.menu.ui.draw;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.view.View;

public final class ViewBackdropSource implements BackdropSource {
    private final View backdropView;

    public ViewBackdropSource(View backdropView) {
        this.backdropView = backdropView;
    }

    @Override
    public Bitmap capture(int targetWidth, int targetHeight) {
        if (backdropView == null || targetWidth <= 0 || targetHeight <= 0) return null;
        int vw = backdropView.getWidth();
        int vh = backdropView.getHeight();
        if (vw <= 0 || vh <= 0) return null;
        try {
            Bitmap bitmap = Bitmap.createBitmap(targetWidth, targetHeight, Bitmap.Config.ARGB_8888);
            Canvas canvas = new Canvas(bitmap);
            canvas.scale(targetWidth / (float) vw, targetHeight / (float) vh);
            backdropView.draw(canvas);
            return bitmap;
        } catch (Throwable t) {
            return null;
        }
    }
}
