package com.starry.menu.ui.draw;

import android.graphics.Path;

/** Minimal SVG path parser supporting the commands used by the built-in icon set. */
public final class SvgPathParser {
    private SvgPathParser() {
    }

    public static Path parse(String data) {
        Path path = new Path();
        if (data == null || data.isEmpty()) return path;
        int n = data.length();
        int[] pos = new int[] {0};
        float cx = 0f, cy = 0f, sx = 0f, sy = 0f;
        float lastCx = 0f, lastCy = 0f, lastQx = 0f, lastQy = 0f;
        char cmd = 0;
        char prev = 0;
        while (true) {
            skipSeparators(data, pos);
            if (pos[0] >= n) break;
            char c = data.charAt(pos[0]);
            if (isCommand(c)) {
                cmd = c;
                pos[0]++;
            } else if (cmd == 0) {
                break;
            } else if (cmd == 'Z' || cmd == 'z') {
                break;
            }
            boolean rel = Character.isLowerCase(cmd);
            char up = Character.toUpperCase(cmd);
            switch (up) {
                case 'M': {
                    float x = next(data, pos, rel ? cx : 0f);
                    float y = next(data, pos, rel ? cy : 0f);
                    path.moveTo(x, y);
                    cx = x; cy = y; sx = x; sy = y;
                    cmd = rel ? 'l' : 'L';
                    prev = 'M';
                    break;
                }
                case 'L': {
                    float x = next(data, pos, rel ? cx : 0f);
                    float y = next(data, pos, rel ? cy : 0f);
                    path.lineTo(x, y);
                    cx = x; cy = y; prev = 'L';
                    break;
                }
                case 'H': {
                    float x = next(data, pos, rel ? cx : 0f);
                    path.lineTo(x, cy);
                    cx = x; prev = 'H';
                    break;
                }
                case 'V': {
                    float y = next(data, pos, rel ? cy : 0f);
                    path.lineTo(cx, y);
                    cy = y; prev = 'V';
                    break;
                }
                case 'C': {
                    float x1 = next(data, pos, rel ? cx : 0f);
                    float y1 = next(data, pos, rel ? cy : 0f);
                    float x2 = next(data, pos, rel ? cx : 0f);
                    float y2 = next(data, pos, rel ? cy : 0f);
                    float x = next(data, pos, rel ? cx : 0f);
                    float y = next(data, pos, rel ? cy : 0f);
                    path.cubicTo(x1, y1, x2, y2, x, y);
                    lastCx = x2; lastCy = y2; cx = x; cy = y; prev = 'C';
                    break;
                }
                case 'S': {
                    float x2 = next(data, pos, rel ? cx : 0f);
                    float y2 = next(data, pos, rel ? cy : 0f);
                    float x = next(data, pos, rel ? cx : 0f);
                    float y = next(data, pos, rel ? cy : 0f);
                    float x1 = (prev == 'C' || prev == 'S') ? 2f * cx - lastCx : cx;
                    float y1 = (prev == 'C' || prev == 'S') ? 2f * cy - lastCy : cy;
                    path.cubicTo(x1, y1, x2, y2, x, y);
                    lastCx = x2; lastCy = y2; cx = x; cy = y; prev = 'S';
                    break;
                }
                case 'Q': {
                    float x1 = next(data, pos, rel ? cx : 0f);
                    float y1 = next(data, pos, rel ? cy : 0f);
                    float x = next(data, pos, rel ? cx : 0f);
                    float y = next(data, pos, rel ? cy : 0f);
                    path.quadTo(x1, y1, x, y);
                    lastQx = x1; lastQy = y1; cx = x; cy = y; prev = 'Q';
                    break;
                }
                case 'T': {
                    float x = next(data, pos, rel ? cx : 0f);
                    float y = next(data, pos, rel ? cy : 0f);
                    float x1 = (prev == 'Q' || prev == 'T') ? 2f * cx - lastQx : cx;
                    float y1 = (prev == 'Q' || prev == 'T') ? 2f * cy - lastQy : cy;
                    path.quadTo(x1, y1, x, y);
                    lastQx = x1; lastQy = y1; cx = x; cy = y; prev = 'T';
                    break;
                }
                case 'A': {
                    float rx = nextRaw(data, pos);
                    float ry = nextRaw(data, pos);
                    float rot = nextRaw(data, pos);
                    float large = nextRaw(data, pos);
                    float sweep = nextRaw(data, pos);
                    float x = next(data, pos, rel ? cx : 0f);
                    float y = next(data, pos, rel ? cy : 0f);
                    arcToCubic(path, cx, cy, rx, ry, rot, large != 0f, sweep != 0f, x, y);
                    cx = x; cy = y; prev = 'A';
                    break;
                }
                case 'Z': {
                    path.close();
                    cx = sx; cy = sy; prev = 'Z';
                    break;
                }
                default:
                    return path;
            }
        }
        return path;
    }

    private static boolean isCommand(char c) {
        return "MmLlHhVvCcSsQqTtAaZz".indexOf(c) >= 0;
    }

    private static void skipSeparators(String s, int[] pos) {
        int n = s.length();
        while (pos[0] < n) {
            char c = s.charAt(pos[0]);
            if (c == ' ' || c == ',' || c == '\n' || c == '\r' || c == '\t') pos[0]++;
            else break;
        }
    }

    private static float next(String s, int[] pos, float offset) {
        return nextRaw(s, pos) + offset;
    }

    private static float nextRaw(String s, int[] pos) {
        skipSeparators(s, pos);
        int n = s.length();
        int start = pos[0];
        if (start >= n) return 0f;
        int i = start;
        char c = s.charAt(i);
        if (c == '+' || c == '-') i++;
        boolean digits = false;
        while (i < n && Character.isDigit(s.charAt(i))) { i++; digits = true; }
        if (i < n && s.charAt(i) == '.') {
            i++;
            while (i < n && Character.isDigit(s.charAt(i))) { i++; digits = true; }
        }
        if (!digits) return 0f;
        if (i < n && (s.charAt(i) == 'e' || s.charAt(i) == 'E')) {
            int save = i;
            i++;
            if (i < n && (s.charAt(i) == '+' || s.charAt(i) == '-')) i++;
            boolean expDigits = false;
            while (i < n && Character.isDigit(s.charAt(i))) { i++; expDigits = true; }
            if (!expDigits) i = save;
        }
        pos[0] = i;
        try {
            return Float.parseFloat(s.substring(start, i));
        } catch (NumberFormatException e) {
            return 0f;
        }
    }

    private static void arcToCubic(Path path, float x1, float y1, float rxIn, float ryIn,
                                   float rotationDeg, boolean largeArc, boolean sweep,
                                   float x2, float y2) {
        float rx = Math.abs(rxIn);
        float ry = Math.abs(ryIn);
        if (rx == 0f || ry == 0f) {
            path.lineTo(x2, y2);
            return;
        }
        double phi = Math.toRadians(rotationDeg % 360.0);
        double cosPhi = Math.cos(phi);
        double sinPhi = Math.sin(phi);
        double dx2 = (x1 - x2) / 2.0;
        double dy2 = (y1 - y2) / 2.0;
        double x1p = cosPhi * dx2 + sinPhi * dy2;
        double y1p = -sinPhi * dx2 + cosPhi * dy2;
        double rx2 = rx * rx;
        double ry2 = ry * ry;
        double x1p2 = x1p * x1p;
        double y1p2 = y1p * y1p;
        double lambda = x1p2 / rx2 + y1p2 / ry2;
        if (lambda > 1.0) {
            double scale = Math.sqrt(lambda);
            rx = (float) (rx * scale);
            ry = (float) (ry * scale);
            rx2 = rx * rx;
            ry2 = ry * ry;
        }
        double numerator = rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2;
        double denominator = rx2 * y1p2 + ry2 * x1p2;
        double coef = denominator == 0.0 ? 0.0 : Math.sqrt(Math.max(0.0, numerator / denominator));
        if (largeArc == sweep) coef = -coef;
        double cxp = coef * (rx * y1p / ry);
        double cyp = coef * (-ry * x1p / rx);
        double cx = cosPhi * cxp - sinPhi * cyp + (x1 + x2) / 2.0;
        double cy = sinPhi * cxp + cosPhi * cyp + (y1 + y2) / 2.0;
        double ux = (x1p - cxp) / rx;
        double uy = (y1p - cyp) / ry;
        double vx = (-x1p - cxp) / rx;
        double vy = (-y1p - cyp) / ry;
        double startAngle = Math.atan2(uy, ux);
        double delta = Math.atan2(ux * vy - uy * vx, ux * vx + uy * vy);
        if (!sweep && delta > 0) delta -= Math.PI * 2.0;
        if (sweep && delta < 0) delta += Math.PI * 2.0;
        int segments = (int) Math.ceil(Math.abs(delta) / (Math.PI / 2.0));
        if (segments < 1) segments = 1;
        double step = delta / segments;
        double t = startAngle;
        for (int s = 0; s < segments; s++) {
            double t2 = t + step;
            double alpha = 4.0 / 3.0 * Math.tan(step / 4.0);
            double cosT1 = Math.cos(t), sinT1 = Math.sin(t);
            double cosT2 = Math.cos(t2), sinT2 = Math.sin(t2);
            double c1x = cosT1 - alpha * sinT1;
            double c1y = sinT1 + alpha * cosT1;
            double c2x = cosT2 + alpha * sinT2;
            double c2y = sinT2 - alpha * cosT2;
            float p1x = mapX(c1x, c1y, rx, ry, cosPhi, sinPhi, cx);
            float p1y = mapY(c1x, c1y, rx, ry, cosPhi, sinPhi, cy);
            float p2x = mapX(c2x, c2y, rx, ry, cosPhi, sinPhi, cx);
            float p2y = mapY(c2x, c2y, rx, ry, cosPhi, sinPhi, cy);
            float ex = mapX(cosT2, sinT2, rx, ry, cosPhi, sinPhi, cx);
            float ey = mapY(cosT2, sinT2, rx, ry, cosPhi, sinPhi, cy);
            path.cubicTo(p1x, p1y, p2x, p2y, ex, ey);
            t = t2;
        }
    }

    private static float mapX(double x, double y, double rx, double ry, double cosPhi, double sinPhi, double cx) {
        return (float) (cosPhi * rx * x - sinPhi * ry * y + cx);
    }

    private static float mapY(double x, double y, double rx, double ry, double cosPhi, double sinPhi, double cy) {
        return (float) (sinPhi * rx * x + cosPhi * ry * y + cy);
    }
}
