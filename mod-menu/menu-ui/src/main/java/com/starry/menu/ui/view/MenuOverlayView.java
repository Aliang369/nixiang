package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.content.Intent;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.net.Uri;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.ConfirmSpec;
import com.starry.menu.model.Announcement;
import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.FeatureUnlockResult;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.ui.draw.BackdropSource;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;

import java.util.List;

public final class MenuOverlayView extends ViewGroup implements MenuController.Listener, FeatureCardView.Host,
        AccountPageView.Listener, SettingsPageView.Listener {
    public interface Listener {
        void onOpenChanged(boolean open);
        void onHideRequested();
        void onExitRequested();
    }

    private static final int WINDOW_MAIN = 0;
    private static final int WINDOW_TERMS = 1;
    private static final int WINDOW_AUTH = 2;

    static final int LANDSCAPE_WIDTH = 2400;
    static final int LANDSCAPE_HEIGHT = 1080;
    static final int PORTRAIT_WIDTH = 1080;
    static final int PORTRAIT_HEIGHT = 1920;
    private final Context context;
    private final ScrimView scrim;
    private final DesignCanvas design;
    private final MenuPanelView panel;
    private final ToastHost toastHost;
    private final ConfirmDialog confirmDialog;
    private final AuthDialog authDialog;
    private final TermsDialog termsDialog;
    private final AnnouncementDialog announcementDialog;
    private int safeLeft, safeTop, safeRight, safeBottom;
    private MenuController controller;
    private Listener listener;
    private boolean open;
    private int window = WINDOW_MAIN;
    private boolean termsAccepted;
    private boolean termsGate;
    private boolean announcementsTriggered;
    private boolean waitingForAnnouncements;
    private boolean motionEnabled = true;
    private ValueAnimator scrimAnim;
    private final Runnable hideTask = new Runnable() {
        @Override
        public void run() {
            if (!open) setVisibility(GONE);
        }
    };

    public MenuOverlayView(Context context) {
        super(context);
        this.context = context;
        setWillNotDraw(true);
        scrim = new ScrimView(context);
        scrim.setOnClickListener(new OnClickListener() {
            @Override
            public void onClick(View v) {
                handleBackdropClick();
            }
        });
        panel = new MenuPanelView(context);
        toastHost = new ToastHost(context);
        confirmDialog = new ConfirmDialog(context);
        authDialog = new AuthDialog(context);
        termsDialog = new TermsDialog(context);
        announcementDialog = new AnnouncementDialog(context);
        design = new DesignCanvas(context);
        design.addView(panel);
        design.addView(announcementDialog);
        design.addView(authDialog);
        design.addView(termsDialog);
        design.addView(toastHost);
        design.addView(confirmDialog);
        addView(scrim);
        addView(design);
        setVisibility(GONE);
    }

    public void bind(MenuController menuController, BackdropSource backdropSource, Listener overlayListener) {
        this.controller = menuController;
        this.listener = overlayListener;
        motionEnabled = true;
        panel.setBackdropSource(backdropSource);
        termsDialog.setBackdropSource(backdropSource);
        authDialog.setBackdropSource(backdropSource);
        panel.bind(menuController, this, new MenuPanelView.Listener() {
            @Override
            public void onCloseRequested() {
                close(true);
            }

            @Override
            public void onTermsRequested() {
                showTermsFromMenu();
            }
        }, this, this);
        termsDialog.bind(new TermsDialog.Listener() {
            @Override
            public void onAgree() {
                onTermsAgreed();
            }

            @Override
            public void onRefuse() {
                if (listener != null) listener.onExitRequested();
            }

            @Override
            public void onOpenMoreGames() {
                openMoreGames();
            }

            @Override
            public void onClosed() {
                onTermsClosed();
            }
        });
        termsDialog.setMotionEnabled(motionEnabled);
        announcementDialog.setMotionEnabled(motionEnabled);
        authDialog.bind(menuController, new AuthDialog.Listener() {
            @Override
            public void onToast(String message, boolean success) {
                toastHost.show(message, success ? MenuController.ToastTone.SUCCESS : MenuController.ToastTone.ERROR);
            }

            @Override
            public void onClosed() {
                onAuthClosed();
            }
        });
        authDialog.setMotionEnabled(motionEnabled);
        toastHost.setMotionEnabled(motionEnabled);
        confirmDialog.setMotionEnabled(motionEnabled);
        scrim.setMotionEnabled(motionEnabled);
        menuController.setListener(this);
        menuController.setAnnouncementListener(new MenuHost.AnnouncementListener() {
            @Override
            public void onAnnouncementsChanged() {
                onAnnouncementsArrived();
            }
        });
    }

    public boolean isOpen() { return open; }


    public void open(boolean animate) {
        if (open) return;
        removeCallbacks(hideTask);
        open = true;
        boolean gate = !termsAccepted;
        termsGate = gate;
        window = gate ? WINDOW_TERMS : WINDOW_MAIN;
        setVisibility(VISIBLE);
        panel.setOpen(false, false);
        if (!animate || !motionEnabled) {
            scrim.setAlpha(1f);
        } else {
            startScrimFadeIn();
        }
        if (gate) {
            termsDialog.show();
        } else {
            panel.setOpen(true, animate);
        }
        if (listener != null) listener.onOpenChanged(true);
    }

    private void startScrimFadeIn() {
        scrim.setAlpha(0f);
        if (scrimAnim != null) { scrimAnim.cancel(); scrimAnim = null; }
        scrimAnim = ValueAnimator.ofFloat(0f, 1f);
        scrimAnim.setDuration(320L);
        scrimAnim.setInterpolator(new DecelerateInterpolator(1.4f));
        scrimAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                scrim.setAlpha((Float) animation.getAnimatedValue());
            }
        });
        scrimAnim.start();
    }

    public void close(boolean animate) {
        if (!open) return;
        open = false;
        window = WINDOW_MAIN;
        termsGate = false;
        waitingForAnnouncements = false;
        announcementDialog.dismissSilently();
        if (confirmDialog.isShowing()) confirmDialog.dismiss(false);
        if (authDialog.isShowing()) authDialog.dismiss(false);
        if (termsDialog.isShowing()) termsDialog.dismiss(false);
        removeCallbacks(hideTask);
        if (!animate || !motionEnabled) {
            scrim.setAlpha(0f);
            panel.setOpen(false, false);
            setVisibility(GONE);
        } else {
            if (scrimAnim != null) { scrimAnim.cancel(); scrimAnim = null; }
            scrimAnim = ValueAnimator.ofFloat(scrim.getAlpha(), 0f);
            scrimAnim.setDuration(280L);
            scrimAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator animation) {
                    scrim.setAlpha((Float) animation.getAnimatedValue());
                }
            });
            scrimAnim.start();
            panel.setOpen(false, true);
            postDelayed(hideTask, 300L);
        }
        if (listener != null) listener.onOpenChanged(false);
    }

    private void showTermsFromMenu() {
        if (!open || window != WINDOW_MAIN) return;
        termsGate = false;
        window = WINDOW_TERMS;
        panel.setOpen(false, false);
        termsDialog.show();
    }

    private void onTermsAgreed() {
        boolean firstGate = termsGate;
        termsAccepted = true;
        termsGate = false;
        toastHost.show(context.getString(R.string.terms_agreed_toast), MenuController.ToastTone.SUCCESS);
        restoreMainWindow();
        if (firstGate) triggerAnnouncementsOnce();
    }

    /** 仅本进程首次同意条款（条款门）后触发一次远程公告；从侧栏再同意不触发。 */
    private void triggerAnnouncementsOnce() {
        if (announcementsTriggered) return;
        announcementsTriggered = true;
        if (controller == null) return;
        if (!controller.areAnnouncementsLoaded()) {
            waitingForAnnouncements = true;
            return;
        }
        showPendingAnnouncements();
    }

    private void onAnnouncementsArrived() {
        if (!waitingForAnnouncements || !open || window != WINDOW_MAIN || controller == null) return;
        if (!controller.areAnnouncementsLoaded()) return;
        waitingForAnnouncements = false;
        showPendingAnnouncements();
    }

    private void showPendingAnnouncements() {
        if (controller == null) return;
        List<Announcement> pending = controller.pendingAnnouncements();
        if (pending == null || pending.isEmpty()) return;
        announcementDialog.show(pending, new AnnouncementDialog.Listener() {
            @Override
            public void onAnnouncementDismissed(Announcement announcement) {
                if (controller != null) controller.markAnnouncementSeen(announcement);
            }

            @Override
            public void onAllDismissed() {
            }
        });
    }

    private void onTermsClosed() {
        if (!open || window != WINDOW_TERMS) return;
        if (termsGate) {
            termsGate = false;
            close(true);
        } else {
            restoreMainWindow();
        }
    }

    private void onAuthClosed() {
        if (!open || window != WINDOW_AUTH) return;
        restoreMainWindow();
    }

    private void restoreMainWindow() {
        if (!open) return;
        window = WINDOW_MAIN;
        termsGate = false;
        panel.setOpen(true, true);
    }

    private void handleBackdropClick() {
        if (announcementDialog.isShowing()) return;
        if (termsDialog.isShowing()) {
            termsDialog.dismissByUser();
            return;
        }
        if (authDialog.isShowing()) {
            authDialog.dismiss(true);
            return;
        }
        if (confirmDialog.isShowing()) {
            confirmDialog.dismiss(false);
            return;
        }
        close(true);
    }

    public boolean handleBack() {
        if (announcementDialog.handleBack()) return true;
        if (termsDialog.handleBack()) return true;
        if (authDialog.handleBack()) return true;
        if (confirmDialog.handleBack()) return true;
        if (open) {
            close(true);
            return true;
        }
        return false;
    }

    @Override
    public WindowInsets onApplyWindowInsets(WindowInsets insets) {
        applyInsets(insets);
        return insets;
    }

    public void applyInsets(WindowInsets insets) {
        if (insets == null) return;
        int left = insets.getSystemWindowInsetLeft();
        int top = insets.getSystemWindowInsetTop();
        int right = insets.getSystemWindowInsetRight();
        int bottom = insets.getSystemWindowInsetBottom();
        if (safeLeft == left && safeTop == top && safeRight == right && safeBottom == bottom) return;
        safeLeft = left;
        safeTop = top;
        safeRight = right;
        safeBottom = bottom;
        requestLayout();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        int exactW = MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY);
        int exactH = MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY);
        scrim.measure(exactW, exactH);
        boolean portrait = height > width;
        int designW = portrait ? PORTRAIT_WIDTH : LANDSCAPE_WIDTH;
        int designH = portrait ? PORTRAIT_HEIGHT : LANDSCAPE_HEIGHT;
        design.setDesignSize(designW, designH);
        design.measure(MeasureSpec.makeMeasureSpec(designW, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(designH, MeasureSpec.EXACTLY));
        float availW = Math.max(1f, width - safeLeft - safeRight);
        float availH = Math.max(1f, height - safeTop - safeBottom);
        float scale = Math.min(availW / designW, availH / designH);
        float left = safeLeft + (availW - designW * scale) / 2f;
        float top = safeTop + (availH - designH * scale) / 2f;
        design.setPivotX(0f);
        design.setPivotY(0f);
        design.setScaleX(scale);
        design.setScaleY(scale);
        design.setTranslationX(left);
        design.setTranslationY(top);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = getWidth();
        int height = getHeight();
        scrim.layout(0, 0, width, height);
        design.layout(0, 0, design.getDesignWidth(), design.getDesignHeight());
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        removeCallbacks(hideTask);
        if (scrimAnim != null) { scrimAnim.cancel(); scrimAnim = null; }
    }

    // MenuController.Listener
    @Override
    public void onMenuDataChanged() {
        panel.refreshAll();
    }

    @Override
    public void onItemStateChanged(String itemId) {
        panel.refreshCard(itemId);
    }

    @Override
    public void onNoticeChanged() {
        panel.refreshNotice();
    }

    @Override
    public void onToast(String message, MenuController.ToastTone tone) {
        toastHost.show(message, tone);
    }

    // AccountPageView.Listener
    @Override
    public void onOpenAuth(boolean registerMode) {
        if (!open || window != WINDOW_MAIN) return;
        window = WINDOW_AUTH;
        panel.setOpen(false, false);
        authDialog.show(registerMode ? AuthDialog.MODE_REGISTER : AuthDialog.MODE_LOGIN);
    }

    @Override
    public void onToast(String message, boolean success) {
        toastHost.show(message, success ? MenuController.ToastTone.SUCCESS : MenuController.ToastTone.ERROR);
    }

    private void openMoreGames() {
        try {
            Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse("https://xgmfyx.cn/"));
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            context.startActivity(intent);
        } catch (Throwable ignored) {
        }
    }

    // SettingsPageView.Listener
    @Override
    public void onHideRequested() {
        if (listener != null) listener.onHideRequested();
    }

    @Override
    public void onExitRequested() {
        if (listener != null) listener.onExitRequested();
    }

    // FeatureCardView.Host
    @Override
    public void onCardAction(FeatureCardView card, MenuItem item) {
        if (controller == null) return;
        if (item.confirm() != null) {
            confirmDialog.show(item.confirm(),
                    context.getString(R.string.menu_confirm_default_title),
                    context.getString(R.string.menu_confirm_default_button),
                    new Runnable() {
                        @Override
                        public void run() {
                            controller.requestAction(item);
                        }
                    });
        } else {
            controller.requestAction(item);
        }
    }

    @Override
    public void onCardFocus(FeatureCardView card, MenuItem item, boolean focused) {
        if (focused) panel.ensureCardVisible(card);
    }

    @Override
    public void onLoginRequested() {
        onOpenAuth(false);
    }

    @Override
    public void onRuleHintRequested(FeatureCardView card, MenuItem item) {
        if (controller == null || item == null) return;
        FeatureRule rule = controller.featureRule(item);
        if (rule.isVip()) {
            toastHost.show(context.getString(R.string.menu_vip_required_toast),
                    MenuController.ToastTone.INFO);
        } else if (rule.isCustom()) {
            toastHost.show(context.getString(R.string.menu_custom_required_toast),
                    MenuController.ToastTone.INFO);
        }
    }

    @Override
    public void onPointsUnlockRequested(FeatureCardView card, final MenuItem item) {
        if (controller == null || item == null) return;
        final FeatureRule rule = controller.featureRule(item);
        if (!rule.isPoints()) return;
        String modeText = rule.isPermanent()
                ? context.getString(R.string.menu_points_mode_permanent)
                : context.getString(R.string.menu_points_mode_day);
        String text = context.getString(R.string.menu_points_confirm_text,
                rule.pointsCost(), modeText, controller.currentPoints());
        ConfirmSpec spec = new ConfirmSpec(
                context.getString(R.string.menu_points_confirm_title),
                text,
                context.getString(R.string.menu_points_confirm_action),
                false);
        confirmDialog.show(spec,
                context.getString(R.string.menu_points_confirm_title),
                context.getString(R.string.menu_points_confirm_action),
                new Runnable() {
                    @Override
                    public void run() {
                        controller.requestPointsUnlock(item, new MenuHost.FeatureUnlockCallback() {
                            @Override
                            public void onResult(FeatureUnlockResult result) {
                                if (result != null && result.ok()) {
                                    if (result.message() != null && !result.message().isEmpty()) {
                                        toastHost.show(result.message(), MenuController.ToastTone.SUCCESS);
                                    }
                                } else {
                                    String msg = result == null ? "" : result.message();
                                    if (msg == null || msg.isEmpty()) {
                                        msg = context.getString(R.string.menu_points_unlock_failed);
                                    }
                                    toastHost.show(msg, MenuController.ToastTone.ERROR);
                                }
                            }
                        });
                    }
                });
    }

    /** Fixed design canvas: every menu child is laid out at 2400x1080 design pixels and scaled uniformly. */
    private static final class DesignCanvas extends ViewGroup {
        private int designW = LANDSCAPE_WIDTH;
        private int designH = LANDSCAPE_HEIGHT;

        DesignCanvas(Context context) {
            super(context);
            setClipChildren(false);
            setClipToPadding(false);
        }

        void setDesignSize(int width, int height) {
            if (designW == width && designH == height) return;
            designW = width;
            designH = height;
            requestLayout();
        }

        int getDesignWidth() { return designW; }
        int getDesignHeight() { return designH; }

        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            int w = MeasureSpec.makeMeasureSpec(designW, MeasureSpec.EXACTLY);
            int h = MeasureSpec.makeMeasureSpec(designH, MeasureSpec.EXACTLY);
            for (int i = 0; i < getChildCount(); i++) {
                getChildAt(i).measure(w, h);
            }
            setMeasuredDimension(designW, designH);
        }

        @Override
        protected void onLayout(boolean changed, int l, int t, int r, int b) {
            for (int i = 0; i < getChildCount(); i++) {
                getChildAt(i).layout(0, 0, designW, designH);
            }
        }
    }

    private static final class ScrimView extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private boolean motionEnabled = true;

        ScrimView(Context context) {
            super(context);
            setClickable(true);
        }

        void setMotionEnabled(boolean value) {
            motionEnabled = value;
        }

        @Override
        protected void onDraw(Canvas canvas) {
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, getWidth(), getHeight(),
                    new int[] { 0x3808081C, 0x8C060716 }, null, Shader.TileMode.CLAMP));
            canvas.drawRect(0f, 0f, getWidth(), getHeight(), paint);
            paint.setShader(null);
        }
    }
}
