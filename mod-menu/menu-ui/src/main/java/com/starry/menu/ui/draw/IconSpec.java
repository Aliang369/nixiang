package com.starry.menu.ui.draw;

import android.graphics.Path;

import java.util.ArrayList;
import java.util.List;

public final class IconSpec {
    public static final class Shape {
        public final Path path;
        public final boolean stroke;

        Shape(Path path, boolean stroke) {
            this.path = path;
            this.stroke = stroke;
        }
    }

    public final List<Shape> shapes = new ArrayList<Shape>();

    public IconSpec stroke(String pathData) {
        shapes.add(new Shape(SvgPathParser.parse(pathData), true));
        return this;
    }

    public IconSpec fill(String pathData) {
        shapes.add(new Shape(SvgPathParser.parse(pathData), false));
        return this;
    }

    public IconSpec strokeCircle(float cx, float cy, float r) {
        Path p = new Path();
        p.addCircle(cx, cy, r, Path.Direction.CW);
        shapes.add(new Shape(p, true));
        return this;
    }

    public IconSpec fillCircle(float cx, float cy, float r) {
        Path p = new Path();
        p.addCircle(cx, cy, r, Path.Direction.CW);
        shapes.add(new Shape(p, false));
        return this;
    }

    public IconSpec strokeEllipse(float cx, float cy, float rx, float ry) {
        Path p = new Path();
        p.addOval(cx - rx, cy - ry, cx + rx, cy + ry, Path.Direction.CW);
        shapes.add(new Shape(p, true));
        return this;
    }
}
