package com.starry.menu.ui.draw;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;

import java.util.HashMap;
import java.util.Map;

public final class StarIcons {
    private static final Map<String, IconSpec> CACHE = new HashMap<String, IconSpec>();

    private StarIcons() {
    }

    public static IconSpec get(String key) {
        String k = key == null ? "spark" : key;
        IconSpec spec = CACHE.get(k);
        if (spec == null) {
            spec = build(k);
            CACHE.put(k, spec);
        }
        return spec;
    }

    public static void draw(Canvas canvas, String key, RectF bounds, int color, Paint strokePaint, Paint fillPaint) {
        IconSpec spec = get(key);
        float scale = Math.min(bounds.width(), bounds.height()) / 24f;
        canvas.save();
        canvas.translate(bounds.left + (bounds.width() - 24f * scale) / 2f,
                bounds.top + (bounds.height() - 24f * scale) / 2f);
        canvas.scale(scale, scale);
        strokePaint.setColor(color);
        strokePaint.setStyle(Paint.Style.STROKE);
        strokePaint.setStrokeWidth(1.8f);
        strokePaint.setStrokeCap(Paint.Cap.ROUND);
        strokePaint.setStrokeJoin(Paint.Join.ROUND);
        fillPaint.setColor(color);
        fillPaint.setStyle(Paint.Style.FILL);
        for (int i = 0; i < spec.shapes.size(); i++) {
            IconSpec.Shape shape = spec.shapes.get(i);
            canvas.drawPath(shape.path, shape.stroke ? strokePaint : fillPaint);
        }
        canvas.restore();
    }

    private static IconSpec build(String key) {
        if ("star".equals(key)) return new IconSpec().fill("M12 2.8 14.9 8.8 21.5 9.8 16.7 14.4 17.9 21 12 17.9 6.1 21 7.3 14.4 2.5 9.8 9.1 8.8Z");
        if ("spark".equals(key)) return new IconSpec()
                .fill("M12 3l1.5 4.9L18.5 9.5l-5 1.6L12 16l-1.5-4.9-5-1.6 5-1.6L12 3Z")
                .fill("M18.5 15.2l.7 2.1 2.1.7-2.1.7-.7 2.1-.7-2.1-2.1-.7 2.1-.7.7-2.1Z");
        if ("bolt".equals(key)) return new IconSpec().stroke("M13.2 2.5 5 13.2h5.6l-1 8.3 8.4-11.2h-5.7l.9-7.8Z");
        if ("shield".equals(key)) return new IconSpec()
                .stroke("M12 3.2 19 6v5.1c0 4.5-2.8 7.7-7 9.7-4.2-2-7-5.2-7-9.7V6l7-2.8Z")
                .stroke("m9.2 12 2 2 3.8-4");
        if ("target".equals(key)) return new IconSpec()
                .strokeCircle(12, 12, 8.2f)
                .strokeCircle(12, 12, 4.5f)
                .fillCircle(12, 12, 1.3f);
        if ("hourglass".equals(key)) return new IconSpec()
                .stroke("M6.5 3.5h11M6.5 20.5h11M7.5 3.5c0 4 2 5.2 4.5 8.5 2.5-3.3 4.5-4.5 4.5-8.5M7.5 20.5c0-4 2-5.2 4.5-8.5 2.5 3.3 4.5 4.5 4.5 8.5");
        if ("coins".equals(key)) return new IconSpec()
                .strokeEllipse(12, 7, 7, 3.2f)
                .stroke("M5 7v4c0 1.8 3.1 3.2 7 3.2s7-1.4 7-3.2V7M5 11v4c0 1.8 3.1 3.2 7 3.2s7-1.4 7-3.2v-4");
        if ("magnet".equals(key)) return new IconSpec()
                .stroke("M6 4v8a6 6 0 0 0 12 0V4h-4v8a2 2 0 0 1-4 0V4H6Z");
        if ("timer".equals(key)) return new IconSpec()
                .strokeCircle(12, 13, 7.5f)
                .stroke("M12 9v4l2.7 1.7M9.5 2.8h5M12 2.8v2.7");
        if ("cloud".equals(key)) return new IconSpec()
                .stroke("M7.3 18.5h9.9a4.1 4.1 0 0 0 .5-8.2A6 6 0 0 0 6.4 9.2a4.8 4.8 0 0 0 .9 9.3Z");
        if ("tag".equals(key)) return new IconSpec()
                .stroke("m4 20 4.2-1 10.6-10.6a2 2 0 0 0-2.8-2.8L5.4 16.2 4 20Z")
                .stroke("m14.8 6.8 2.8 2.8");
        if ("palette".equals(key)) return new IconSpec()
                .stroke("M12 3a9 9 0 1 0 0 18h1.2a1.7 1.7 0 0 0 1.1-3 .9.9 0 0 1 .6-1.6h2.2A3.9 3.9 0 0 0 21 12.5 9.5 9.5 0 0 0 12 3Z")
                .fillCircle(7.7f, 11, 0.9f)
                .fillCircle(10, 7.6f, 0.9f)
                .fillCircle(14, 7.6f, 0.9f);
        if ("wind".equals(key)) return new IconSpec()
                .stroke("M3 8.5h10.5a3 3 0 1 0-3-3M3 12.5h15a3 3 0 1 1-3 3M3 16.5h6");
        if ("power".equals(key)) return new IconSpec()
                .stroke("M12 2.8v9M6.2 6.4a8 8 0 1 0 11.6 0");
        if ("refresh".equals(key)) return new IconSpec()
                .stroke("M19.5 8.3A8.1 8.1 0 1 0 20 15.2M19.5 3.8v4.5h-4.5");
        if ("info".equals(key)) return new IconSpec()
                .strokeCircle(12, 12, 9)
                .stroke("M12 10.6v5.3M12 7.4h.01");
        if ("close".equals(key)) return new IconSpec().stroke("m6 6 12 12M18 6 6 18");
        if ("check".equals(key)) return new IconSpec().stroke("m4.5 12.5 4.6 4.6L19.5 6.8");
        if ("sliders".equals(key)) return new IconSpec()
                .stroke("M4 7h9M17 7h3M4 17h3M11 17h9M4 12h4M12 12h8")
                .strokeCircle(15, 7, 2)
                .strokeCircle(9, 17, 2)
                .strokeCircle(10, 12, 2);
        if ("flame".equals(key)) return new IconSpec()
                .stroke("M12 3c1 4 5 5.5 5 10a5 5 0 0 1-10 0c0-2.4 1.2-4.1 3-6 .2 1.7 1 2.6 2 3.2.5-2.6 0-4.7 0-7.2Z");
        if ("user".equals(key)) return new IconSpec()
                .strokeCircle(12, 8, 3.6f)
                .stroke("M5 19.6c1.6-3.7 4-5.5 7-5.5s5.4 1.8 7 5.5");
        if ("crown".equals(key)) return new IconSpec()
                .stroke("M5 16.5h14l-1.7-7.5-3.7 3L12 6l-1.6 6-3.7-3L5 16.5Z")
                .stroke("M5 20h14");
        if ("book".equals(key)) return new IconSpec()
                .stroke("M5 5.5A2.5 2.5 0 0 1 7.5 3H19v14H7.5A2.5 2.5 0 0 0 5 19.5Z")
                .stroke("M19 17H7.5A2.5 2.5 0 0 0 5 19.5")
                .stroke("M8.5 7h6.5");
        if ("alert".equals(key)) return new IconSpec()
                .stroke("M12 3.5 21 19H3L12 3.5Z")
                .stroke("M12 9.5v5M12 17h.01");
        if ("device".equals(key)) return new IconSpec()
                .stroke("M8 3h8a1.5 1.5 0 0 1 1.5 1.5v15A1.5 1.5 0 0 1 16 21H8a1.5 1.5 0 0 1-1.5-1.5v-15A1.5 1.5 0 0 1 8 3Z")
                .stroke("M10.5 18h3");
        if ("lock".equals(key)) return new IconSpec()
                .stroke("M7 10.5h10a1.5 1.5 0 0 1 1.5 1.5v7A1.5 1.5 0 0 1 17 20.5H7A1.5 1.5 0 0 1 5.5 19v-7A1.5 1.5 0 0 1 7 10.5Z")
                .stroke("M8.5 10.5V7.8a3.5 3.5 0 0 1 7 0v2.7");
        if ("link".equals(key)) return new IconSpec()
                .stroke("M10 14a4 4 0 0 0 5.7 0l2.8-2.8a4 4 0 0 0-5.7-5.7L11.5 6.8")
                .stroke("M14 10a4 4 0 0 0-5.7 0l-2.8 2.8a4 4 0 0 0 5.7 5.7l1.3-1.3");
        if ("eyeOff".equals(key)) return new IconSpec()
                .stroke("M3 3l18 18M10.6 5.4A9.5 9.5 0 0 1 12 5.2c5 0 8.6 3.8 10 6.8a14.6 14.6 0 0 1-3.4 4.3M6.3 6.9A14 14 0 0 0 2 12c1.4 3 5 6.8 10 6.8 1.7 0 3.2-.4 4.5-1M9.9 9.9a3 3 0 0 0 4.2 4.2");
        if ("logout".equals(key)) return new IconSpec()
                .stroke("M10 4H6a1.5 1.5 0 0 0-1.5 1.5v13A1.5 1.5 0 0 0 6 20h4")
                .stroke("M14 8l4 4-4 4M18 12H9");
        if ("clock".equals(key)) return new IconSpec()
                .strokeCircle(12, 12, 8.5f)
                .stroke("M12 7.5V12l3 2");
        if ("chevron".equals(key)) return new IconSpec().stroke("m9 6 6 6-6 6");
        if ("sparkle".equals(key)) return new IconSpec()
                .stroke("M12 3v4M12 17v4M3 12h4M17 12h4M6 6l2.5 2.5M15.5 15.5 18 18M18 6l-2.5 2.5M8.5 15.5 6 18");
        return new IconSpec().fill("M12 3l1.5 4.9L18.5 9.5l-5 1.6L12 16l-1.5-4.9-5-1.6 5-1.6L12 3Z");
    }
}
