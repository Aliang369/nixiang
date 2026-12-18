package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.ViewGroup;

import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountResult;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

/** Account tab landing page: logged-out prompt with login/register entries, or the signed-in summary. */
public final class AccountPageView extends ViewGroup {
    public interface Listener {
        void onOpenAuth(boolean registerMode);
        void onToast(String message, boolean success);
    }

    private static final int NONE = 0;
    private static final int PRIMARY = 1;
    private static final int GHOST = 2;

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final TextPaint titlePaint;
    private final TextPaint descPaint;
    private final TextPaint primaryTextPaint;
    private final TextPaint ghostTextPaint;
    private final TextPaint profileNamePaint;
    private final TextPaint profileEmailPaint;
    private final TextPaint profileLabelPaint;
    private final TextPaint profilePointsPaint;
    private final TextPaint profileVipPaint;
    private final RectF avatarRect = new RectF();
    private final RectF primaryRect = new RectF();
    private final RectF ghostRect = new RectF();
    private final RectF iconRect = new RectF();
    private final RectF cardRect = new RectF();
    private final RectF profileCardRect = new RectF();
    private final RectF pointsTileRect = new RectF();
    private final RectF vipTileRect = new RectF();
    private final RectF coinsIconRect = new RectF();
    private final RectF crownIconRect = new RectF();
    private final Path clipPath = new Path();
    private final Bitmap logo;
    private MenuController controller;
    private AccentPalette accent = AccentPalette.GOLD;
    private Listener listener;
    private boolean motionEnabled = true;
    private boolean loggedIn;
    private boolean loggingOut;
    private String titleCache = "";
    private String descCache = "";
    private String usernameCache = "";
    private String emailCache = "";
    private String pointsCache = "";
    private String vipCache = "";
    private boolean vipPaid;
    private StaticLayout descLayout;
    private int descWidth = -1;
    private float contentHeight;
    private float loggedInCardHeight;
    private Bitmap avatarBitmap;
    private String requestedAvatarUrl = "";
    private int pressed = NONE;
    private float pressScale = 1f;

    public AccountPageView(Context context) {
        super(context);
        this.context = context;
        density = StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        titlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 21f), StarTokens.BOLD);
        descPaint = textPaint(StarTokens.alpha(0xFFD3DCEC, 0.88f), StarTokens.sp(context, 11.5f), StarTokens.SANS);
        primaryTextPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 12.5f), StarTokens.BOLD);
        ghostTextPaint = textPaint(0xFFF3F0FF, StarTokens.sp(context, 12.5f), StarTokens.MEDIUM);
        profileNamePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 17f), StarTokens.BOLD);
        profileEmailPaint = textPaint(StarTokens.alpha(0xFFC7D2FE, 0.74f), StarTokens.sp(context, 11f), StarTokens.SANS);
        profileLabelPaint = textPaint(StarTokens.alpha(0xFFD3DCEC, 0.78f), StarTokens.sp(context, 10.5f), StarTokens.MEDIUM);
        profilePointsPaint = textPaint(0xFFFDE68A, StarTokens.sp(context, 22f), StarTokens.BOLD);
        profileVipPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 17f), StarTokens.BOLD);
        borderPaint.setStyle(Paint.Style.STROKE);
        Bitmap decoded = null;
        try { decoded = BitmapFactory.decodeResource(context.getResources(), R.drawable.orb_icon); } catch (Throwable ignored) { }
        logo = decoded;
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface typeface) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(typeface);
        return p;
    }

    private float dp(float v) { return v * density; }

    public void bind(MenuController menuController, AccentPalette palette, boolean motion, Listener pageListener) {
        this.controller = menuController;
        this.accent = palette == null ? AccentPalette.GOLD : palette;
        this.motionEnabled = motion;
        this.listener = pageListener;
        refresh();
    }

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        if (!motion) {
            pressed = NONE;
            pressScale = 1f;
        }
        invalidate();
    }

    public boolean isLoggedIn() {
        return loggedIn;
    }

    public void refresh() {
        AccountSnapshot account = controller == null ? null : controller.account();
        boolean nowLoggedIn = account != null && account.loggedIn();
        String title = nowLoggedIn ? account.nickname() : context.getString(R.string.account_landing_title);
        String desc;
        if (nowLoggedIn) {
            String email = account.email();
            desc = email == null || email.isEmpty()
                    ? context.getString(R.string.account_logged_in_desc_none)
                    : context.getString(R.string.account_logged_in_desc, email);
        } else {
            desc = context.getString(R.string.account_landing_desc);
        }
        loggedIn = nowLoggedIn;
        if (!title.equals(titleCache) || !desc.equals(descCache)) {
            titleCache = title;
            descCache = desc;
            descLayout = null;
            descWidth = -1;
        }
        if (nowLoggedIn) {
            usernameCache = account.username();
            emailCache = account.email();
            if (emailCache == null || emailCache.trim().isEmpty()) {
                emailCache = usernameCache.isEmpty() ? "" : "@" + usernameCache;
            }
            pointsCache = String.valueOf(account.points());
            String vip = account.vipName();
            vipPaid = account.vipLevel() > 0 && vip != null && !vip.trim().isEmpty();
            if (vip == null || vip.trim().isEmpty()) {
                vip = account.vipLevel() > 0
                        ? ("VIP" + account.vipLevel())
                        : context.getString(R.string.account_profile_ordinary);
            }
            vipCache = vip;
        } else {
            usernameCache = "";
            emailCache = "";
            pointsCache = "";
            vipCache = "";
            vipPaid = false;
        }
        refreshAvatar(nowLoggedIn ? account.avatarUrl() : "");
        requestLayout();
        invalidate();
    }

    private void refreshAvatar(final String url) {
        String safe = url == null ? "" : url;
        if (safe.equals(requestedAvatarUrl)) return;
        requestedAvatarUrl = safe;
        avatarBitmap = null;
        if (safe.isEmpty()) {
            invalidate();
            return;
        }
        Bitmap cached = AvatarLoader.cached(safe);
        if (cached != null) {
            avatarBitmap = cached;
            invalidate();
            return;
        }
        AvatarLoader.load(safe, new AvatarLoader.Callback() {
            @Override
            public void onLoaded(String loadedUrl, Bitmap bitmap) {
                if (!loadedUrl.equals(requestedAvatarUrl)) return;
                avatarBitmap = bitmap;
                invalidate();
            }
        });
    }

    private void ensureDescLayout(int width) {
        int innerWidth = Math.max(1, width - (int) dp(40f));
        if (descWidth == innerWidth && descLayout != null) return;
        descWidth = innerWidth;
        descLayout = TextLayouts.build(descCache, descPaint, innerWidth, 4, 1.28f);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (width <= 0) width = getResources().getDisplayMetrics().widthPixels;
        if (loggedIn) {
            float profileHeight = dp(78f);
            float statHeight = dp(68f);
            float logoutHeight = dp(44f);
            float gap = dp(10f);
            loggedInCardHeight = profileHeight + gap + statHeight + gap + logoutHeight;
            contentHeight = loggedInCardHeight + dp(24f) * 2f;
            setMeasuredDimension(width, (int) Math.ceil(contentHeight));
            return;
        }
        ensureDescLayout(width);
        float avatarSize = dp(58f);
        float titleHeight = titlePaint.descent() - titlePaint.ascent();
        float descHeight = descLayout == null ? 0f : descLayout.getHeight();
        float btnHeight = dp(40f);
        contentHeight = avatarSize + dp(12f) + titleHeight + dp(8f) + descHeight + dp(20f) + btnHeight;
        int measuredHeight = (int) Math.ceil(contentHeight + dp(24f) * 2f);
        setMeasuredDimension(width, measuredHeight);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        // No child views: every element is drawn directly on the canvas.
    }

    private void updateRects() {
        int width = getWidth();
        int height = getHeight();
        float cx = width / 2f;
        if (loggedIn) {
            float cardW = Math.max(dp(160f), Math.min(width - dp(40f), dp(680f)));
            float cardLeft = (width - cardW) / 2f;
            float cardTop = dp(16f);
            float profileHeight = dp(78f);
            float statHeight = dp(68f);
            float logoutHeight = dp(44f);
            float gap = dp(10f);
            profileCardRect.set(cardLeft, cardTop, cardLeft + cardW, cardTop + profileHeight);
            float avatarSize = dp(48f);
            float avatarLeft = cardLeft + dp(16f);
            float avatarTop = cardTop + (profileHeight - avatarSize) / 2f;
            avatarRect.set(avatarLeft, avatarTop, avatarLeft + avatarSize, avatarTop + avatarSize);
            float statTop = cardTop + profileHeight + gap;
            float tileGap = dp(12f);
            float tileW = Math.max(dp(60f), (cardW - tileGap) / 2f);
            pointsTileRect.set(cardLeft, statTop, cardLeft + tileW, statTop + statHeight);
            vipTileRect.set(pointsTileRect.right + tileGap, statTop, cardLeft + cardW, statTop + statHeight);
            float logoutTop = statTop + statHeight + gap;
            primaryRect.setEmpty();
            ghostRect.set(cardLeft, logoutTop, cardLeft + cardW, logoutTop + logoutHeight);
            return;
        }
        float top = Math.max(dp(24f), (height - contentHeight) / 2f);
        float avatarSize = dp(58f);
        avatarRect.set(cx - avatarSize / 2f, top, cx + avatarSize / 2f, top + avatarSize);
        float titleHeight = titlePaint.descent() - titlePaint.ascent();
        float descHeight = descLayout == null ? 0f : descLayout.getHeight();
        float buttonsTop = top + avatarSize + dp(12f) + titleHeight + dp(8f) + descHeight + dp(20f);
        float btnHeight = dp(40f);
        int innerWidth = Math.max(0, width - (int) dp(40f));
        float gap = dp(10f);
        float total = Math.min(innerWidth, dp(330f));
        float btnWidth = (total - gap) / 2f;
        float left = cx - total / 2f;
        primaryRect.set(left, buttonsTop, left + btnWidth, buttonsTop + btnHeight);
        ghostRect.set(left + btnWidth + gap, buttonsTop, left + total, buttonsTop + btnHeight);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (titleCache.isEmpty()) return;
        updateRects();
        if (loggedIn) {
            drawLoggedIn(canvas);
            return;
        }
        drawAvatar(canvas);
        drawTitleAndDesc(canvas);
        drawButton(canvas, primaryRect, true, false);
        drawButton(canvas, ghostRect, false, false);
    }

    private void drawLoggedIn(Canvas canvas) {
        drawProfileCard(canvas);
        drawAvatar(canvas);
        drawProfileHeader(canvas);
        drawStatTile(canvas, pointsTileRect, context.getString(R.string.account_profile_points),
                pointsCache, "coins", 0xFFFBBF24, 0xFFFDE68A, profilePointsPaint);
        drawStatTile(canvas, vipTileRect, context.getString(R.string.account_profile_vip),
                vipCache, "gem", 0xFFFBBF24, vipPaid ? 0xFFFDE68A : 0xFFFFFFFF, profileVipPaint);
        drawLogoutBlock(canvas);
    }

    private void drawProfileCard(Canvas canvas) {
        float radius = dp(18f);
        StarPaint.drawGlow(canvas, profileCardRect, radius, 0xFF8B5CF6, 0.8f, paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(new LinearGradient(profileCardRect.left, profileCardRect.top,
                profileCardRect.right, profileCardRect.bottom,
                new int[] { StarTokens.alpha(0xFF1B1748, 0.78f), StarTokens.alpha(0xFF12122E, 0.72f),
                        StarTokens.alpha(0xFF0C0B24, 0.76f) },
                new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(profileCardRect, radius, radius, paint);
        paint.setShader(new LinearGradient(profileCardRect.left, profileCardRect.top,
                profileCardRect.left, profileCardRect.top + dp(56f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.09f), 0x00FFFFFF }, null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(profileCardRect, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFE9DDFF, 0.26f));
        canvas.drawRoundRect(profileCardRect, radius, radius, borderPaint);
    }

    private void drawProfileHeader(Canvas canvas) {
        float textLeft = avatarRect.right + dp(12f);
        float maxText = Math.max(dp(30f), profileCardRect.right - dp(16f) - textLeft);
        float titleHeight = profileNamePaint.descent() - profileNamePaint.ascent();
        float emailHeight = profileEmailPaint.descent() - profileEmailPaint.ascent();
        float lineGap = dp(3f);
        float blockHeight = titleHeight + lineGap + emailHeight;
        float textTop = profileCardRect.top + (profileCardRect.height() - blockHeight) / 2f;
        float titleBaseline = textTop - profileNamePaint.ascent();
        CharSequence name = TextUtils.ellipsize(titleCache, profileNamePaint, maxText, TextUtils.TruncateAt.END);
        profileNamePaint.setShadowLayer(dp(4f), 0f, dp(1f), StarTokens.alpha(0xFF0A1226, 0.45f));
        canvas.drawText(name, 0, name.length(), textLeft, titleBaseline, profileNamePaint);
        profileNamePaint.clearShadowLayer();
        if (!emailCache.isEmpty()) {
            float emailBaseline = textTop + titleHeight + lineGap - profileEmailPaint.ascent();
            CharSequence email = TextUtils.ellipsize(emailCache, profileEmailPaint, maxText, TextUtils.TruncateAt.END);
            canvas.drawText(email, 0, email.length(), textLeft, emailBaseline, profileEmailPaint);
        }
    }

    private void drawStatTile(Canvas canvas, RectF tile, String label, String value, String iconKey,
                              int iconColor, int valueColor, TextPaint valuePaint) {
        float radius = dp(16f);
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFF17143A, 0.62f));
        canvas.drawRoundRect(tile, radius, radius, paint);
        paint.setShader(new LinearGradient(tile.left, tile.top, tile.left, tile.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.08f), StarTokens.alpha(0xFFFFFFFF, 0.015f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(tile, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFE9DDFF, 0.20f));
        canvas.drawRoundRect(tile, radius, radius, borderPaint);

        float padX = dp(14f);
        float iconSize = dp(14f);
        float iconTop = tile.top + dp(12f);
        RectF iconBox = "coins".equals(iconKey) ? coinsIconRect : crownIconRect;
        iconBox.set(tile.left + padX, iconTop, tile.left + padX + iconSize, iconTop + iconSize);
        StarIcons.draw(canvas, iconKey, iconBox, iconColor, iconStroke, iconFill);
        float labelBaseline = iconBox.centerY() - (profileLabelPaint.ascent() + profileLabelPaint.descent()) / 2f;
        canvas.drawText(label, iconBox.right + dp(8f), labelBaseline, profileLabelPaint);

        float maxValue = Math.max(dp(20f), tile.width() - padX * 2f);
        CharSequence shown = TextUtils.ellipsize(value == null ? "" : value, valuePaint, maxValue,
                TextUtils.TruncateAt.END);
        valuePaint.setColor(valueColor);
        float valueBaseline = tile.top + dp(31f) - valuePaint.ascent();
        canvas.drawText(shown, 0, shown.length(), tile.left + padX, valueBaseline, valuePaint);
    }

    private void drawLogoutBlock(Canvas canvas) {
        RectF rect = ghostRect;
        if (rect.isEmpty()) return;
        boolean active = pressed == GHOST;
        float scale = active && motionEnabled ? pressScale : 1f;
        canvas.save();
        canvas.scale(scale, scale, rect.centerX(), rect.centerY());
        float radius = dp(15f);
        float stroke = dp(1f);
        float inset = stroke / 2f;
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFF120F2C, 0.42f));
        canvas.drawRoundRect(rect, radius, radius, paint);
        paint.setShader(new LinearGradient(rect.left, rect.top, rect.left, rect.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, active ? 0.10f : 0.06f),
                        StarTokens.alpha(0xFFFFFFFF, 0.01f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(rect, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setShader(null);
        borderPaint.setStrokeWidth(stroke);
        borderPaint.setColor(StarTokens.alpha(0xFFE4DCFF, active ? 0.70f : 0.34f));
        canvas.drawRoundRect(rect.left + inset, rect.top + inset, rect.right - inset, rect.bottom - inset,
                radius - inset, radius - inset, borderPaint);

        String label = loggingOut ? context.getString(R.string.menu_processing)
                : context.getString(R.string.account_logout_button);
        float iconSize = dp(16f);
        float iconGap = dp(8f);
        float textWidth = ghostTextPaint.measureText(label);
        float total = iconSize + iconGap + textWidth;
        float startX = rect.centerX() - total / 2f;
        float cy = rect.centerY();
        iconRect.set(startX, cy - iconSize / 2f, startX + iconSize, cy + iconSize / 2f);
        StarIcons.draw(canvas, "logout", iconRect, StarTokens.alpha(0xFFE4DCFF, active ? 0.95f : 0.82f),
                iconStroke, iconFill);
        float baseline = cy - (ghostTextPaint.ascent() + ghostTextPaint.descent()) / 2f;
        ghostTextPaint.setColor(active ? 0xFFFFFFFF : 0xFFF3F0FF);
        canvas.drawText(label, startX + iconSize + iconGap, baseline, ghostTextPaint);
        canvas.restore();
    }

    private void drawAvatar(Canvas canvas) {
        float cx = avatarRect.centerX();
        float cy = avatarRect.centerY();
        float radius = avatarRect.width() / 2f;
        paint.setShader(null);
        paint.setAlpha(255);
        paint.setShader(new RadialGradient(cx, cy, radius * 1.75f,
                new int[] { StarTokens.alpha(0xFFA78BFA, 0.32f), StarTokens.alpha(0xFF6D4AD6, 0.10f), 0x00FFFFFF },
                new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, radius * 1.75f, paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFF141233, 0.92f));
        canvas.drawCircle(cx, cy, radius, paint);
        float ringWidth = dp(2.2f);
        borderPaint.setStrokeWidth(ringWidth);
        borderPaint.setShader(new LinearGradient(avatarRect.left, avatarRect.top, avatarRect.right, avatarRect.bottom,
                new int[] { 0xFFE9DDFF, 0xFFA78BFA, 0xFF7C5CE0 },
                new float[] { 0f, 0.5f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, radius - ringWidth / 2f, borderPaint);
        borderPaint.setShader(null);
        float inset = ringWidth + dp(2f);
        float clipRadius = radius - inset;
        clipPath.reset();
        clipPath.addCircle(cx, cy, clipRadius, Path.Direction.CW);
        canvas.save();
        canvas.clipPath(clipPath);
        Bitmap portrait = avatarBitmap != null && !avatarBitmap.isRecycled() ? avatarBitmap : logo;
        if (portrait != null && !portrait.isRecycled()) {
            RectF logoRect = new RectF(cx - clipRadius, cy - clipRadius, cx + clipRadius, cy + clipRadius);
            canvas.drawBitmap(portrait, null, logoRect, bitmapPaint);
        } else {
            paint.setColor(StarTokens.alpha(0xFF6D4AD6, 0.85f));
            canvas.drawCircle(cx, cy, clipRadius, paint);
            iconRect.set(cx - clipRadius * 0.55f, cy - clipRadius * 0.55f, cx + clipRadius * 0.55f, cy + clipRadius * 0.55f);
            StarIcons.draw(canvas, "user", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
        }
        canvas.restore();
        // online indicator dot at the lower-right edge of the avatar
        float dotR = Math.min(dp(6.5f), radius * 0.24f);
        float dotCx = cx + radius * 0.64f;
        float dotCy = cy + radius * 0.64f;
        paint.setColor(0xFF141233);
        canvas.drawCircle(dotCx, dotCy, dotR + dp(2.4f), paint);
        paint.setColor(0xFF3DE0A2);
        canvas.drawCircle(dotCx, dotCy, dotR, paint);
        paint.setShader(new RadialGradient(dotCx - dotR * 0.3f, dotCy - dotR * 0.3f, dotR * 1.3f,
                new int[] { 0xFFB8FFE1, 0x003DE0A2 }, null, Shader.TileMode.CLAMP));
        canvas.drawCircle(dotCx, dotCy, dotR, paint);
        paint.setShader(null);
    }

    private void drawTitleAndDesc(Canvas canvas) {
        int width = getWidth();
        float cx = width / 2f;
        float avatarSize = dp(58f);
        float top = avatarRect.top;
        float titleTop = top + avatarSize + dp(12f);
        float titleBaseline = titleTop - titlePaint.ascent();
        float maxTitle = Math.max(dp(40f), width - dp(40f));
        CharSequence title = TextUtils.ellipsize(titleCache, titlePaint, maxTitle, TextUtils.TruncateAt.END);
        float titleWidth = titlePaint.measureText(title, 0, title.length());
        // soft glow under the heading keeps it readable over bright glass
        titlePaint.setShadowLayer(dp(6f), 0f, dp(1.5f), StarTokens.alpha(0xFF0A1226, 0.55f));
        canvas.drawText(title, 0, title.length(), cx - titleWidth / 2f, titleBaseline, titlePaint);
        titlePaint.clearShadowLayer();
        float titleHeight = titlePaint.descent() - titlePaint.ascent();
        float descTop = titleTop + titleHeight + dp(8f);
        if (descLayout != null) {
            for (int i = 0; i < descLayout.getLineCount(); i++) {
                CharSequence line = descCache.subSequence(descLayout.getLineStart(i), descLayout.getLineEnd(i));
                float lineWidth = descPaint.measureText(line, 0, line.length());
                canvas.drawText(line, 0, line.length(), cx - lineWidth / 2f, descTop + descLayout.getLineBaseline(i), descPaint);
            }
        }
    }

    private void drawButton(Canvas canvas, RectF rect, boolean primary, boolean logout) {
        if (rect.isEmpty()) return;
        int state = primary ? PRIMARY : GHOST;
        boolean active = pressed == state;
        if (!active) pressScale = 1f;
        float scale = (active && motionEnabled) ? pressScale : 1f;
        canvas.save();
        canvas.scale(scale, scale, rect.centerX(), rect.centerY());
        float stroke = dp(1f);
        float inset = stroke / 2f;
        cardRect.set(rect.left + inset, rect.top + inset, rect.right - inset, rect.bottom - inset);
        float radius = dp(15f);
        if (primary) {
            paint.setShader(null);
            paint.setAlpha(255);
            paint.setColor(StarTokens.alpha(0xFF8B5CF6, 0.30f));
            canvas.drawRoundRect(rect, radius + dp(2f), radius + dp(2f), paint);
            paint.setShader(new LinearGradient(rect.left, rect.top, rect.left, rect.bottom,
                    new int[] { active ? 0xFFBBA6FF : 0xFFA78BFA, active ? 0xFF6D4AD6 : 0xFF7A57DC, 0xFF5733A8 },
                    new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(new LinearGradient(rect.left, rect.top, rect.left, rect.top + rect.height() * 0.5f,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.28f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            borderPaint.setStrokeWidth(stroke);
            borderPaint.setColor(StarTokens.alpha(0xFFE9DDFF, active ? 0.90f : 0.62f));
            canvas.drawRoundRect(cardRect, radius - inset, radius - inset, borderPaint);
            String label = loggingOut ? context.getString(R.string.menu_processing)
                    : context.getString(R.string.account_landing_login);
            float baseline = rect.centerY() - (primaryTextPaint.descent() + primaryTextPaint.ascent()) / 2f;
            float textWidth = primaryTextPaint.measureText(label);
            primaryTextPaint.setShadowLayer(dp(2f), 0f, dp(1f), StarTokens.alpha(0xFF150F33, 0.45f));
            canvas.drawText(label, rect.centerX() - textWidth / 2f, baseline, primaryTextPaint);
            primaryTextPaint.clearShadowLayer();
        } else {
            paint.setShader(null);
            paint.setAlpha(255);
            paint.setColor(StarTokens.alpha(0xFF120F2C, 0.42f));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(new LinearGradient(rect.left, rect.top, rect.left, rect.bottom,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, active ? 0.12f : 0.07f), StarTokens.alpha(0xFFFFFFFF, 0.02f) },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            borderPaint.setStrokeWidth(stroke);
            borderPaint.setColor(StarTokens.alpha(0xFFE4DCFF, active ? 0.70f : 0.38f));
            canvas.drawRoundRect(cardRect, radius - inset, radius - inset, borderPaint);
            String label;
            if (logout) {
                label = loggingOut ? context.getString(R.string.menu_processing)
                        : context.getString(R.string.account_logout_button);
            } else {
                label = context.getString(R.string.account_landing_register);
            }
            float baseline = rect.centerY() - (ghostTextPaint.descent() + ghostTextPaint.ascent()) / 2f;
            float textWidth = ghostTextPaint.measureText(label);
            canvas.drawText(label, rect.centerX() - textWidth / 2f, baseline, ghostTextPaint);
        }
        canvas.restore();
    }

    private void trigger(int which) {
        if (controller == null || loggingOut) return;
        if (which == PRIMARY) {
            if (listener != null) listener.onOpenAuth(false);
        } else if (which == GHOST) {
            if (!loggedIn) {
                if (listener != null) listener.onOpenAuth(true);
            } else {
                startLogout();
            }
        }
    }

    private void startLogout() {
        if (loggingOut || controller == null) return;
        loggingOut = true;
        invalidate();
        controller.accountGateway().logout(new AccountGateway.Callback() {
            @Override
            public void onResult(AccountResult result) {
                loggingOut = false;
                refresh();
                if (listener != null && result != null) {
                    listener.onToast(result.message(), result.ok());
                }
            }
        });
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        updateRects();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = hitTest(event.getX(), event.getY());
                if (pressed != NONE) {
                    pressScale = motionEnabled ? 0.965f : 1f;
                    invalidate();
                    return true;
                }
                return false;
            case MotionEvent.ACTION_MOVE:
                if (pressed != NONE) {
                    int inside = hitTest(event.getX(), event.getY());
                    if (inside != pressed) {
                        pressed = NONE;
                        pressScale = 1f;
                        invalidate();
                    }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_UP:
                if (pressed != NONE) {
                    int released = pressed;
                    boolean hit = hitTest(event.getX(), event.getY()) == released;
                    pressed = NONE;
                    pressScale = 1f;
                    invalidate();
                    if (hit) {
                        performClick();
                        trigger(released);
                    }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_CANCEL:
                if (pressed != NONE) {
                    pressed = NONE;
                    pressScale = 1f;
                    invalidate();
                    return true;
                }
                return false;
            default:
                return super.onTouchEvent(event);
        }
    }

    private int hitTest(float x, float y) {
        if (!loggedIn && !primaryRect.isEmpty() && primaryRect.contains(x, y)) return PRIMARY;
        if (!ghostRect.isEmpty() && ghostRect.contains(x, y)) return GHOST;
        return NONE;
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }
}