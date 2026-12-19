package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.Build;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.AccelerateDecelerateInterpolator;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuOption;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

public final class FeatureCardView extends ViewGroup {
    public interface Host {
        void onCardAction(FeatureCardView card, MenuItem item);
        void onCardFocus(FeatureCardView card, MenuItem item, boolean focused);
        /** 账号登录模式未登录时点「登录解锁」：直接打开登录窗口。 */
        default void onLoginRequested() { }
        /** 会员专属 / 定制专属锁定项点击：纯提示（不发起操作）。 */
        default void onRuleHintRequested(FeatureCardView card, MenuItem item) { }
        /** 积分解锁项点击：弹确认框并扣分购买。 */
        default void onPointsUnlockRequested(FeatureCardView card, MenuItem item) { }
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint;
    private final TextPaint descPaint;
    private final TextPaint tagPaint;
    private final TextPaint statusPaint;
    private final TextPaint pillPaint;
    private final RectF cardRect = new RectF();
    private final RectF borderRect = new RectF();
    private final RectF pillRect = new RectF();
    private final Path clipPath = new Path();

    private MenuController controller;
    private MenuItem item;
    private MenuItem inputAction;
    private AccentPalette accent = AccentPalette.VIOLET;
    private Host host;
    private View control;
    private GlassButton inputActionButton;
    private GlassButton forbiddenButton;
    private GlassButton loginButton;
    private GlassButton ruleButton;
    private boolean gameStopped;
    private boolean loginLocked;
    private boolean ruleLocked;
    private boolean policyDisabled;
    private boolean versionBlocked;
    private boolean portrait;
    private StaticLayout descLayout;
    private int descWidth = -1;
    private boolean motionEnabled = true;
    private boolean firstBind = true;
    private boolean available = true;
    private boolean busy;
    private boolean pressed;
    private float sweep = 0f;
    private ValueAnimator sweepAnim;
    private float activePulse = 0f;
    private ValueAnimator activePulseAnim;
    private double sliderDisplay;
    private boolean downInside;

    public FeatureCardView(Context context) {
        super(context);
        this.context = context;
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        titlePaint = StarTokensText.of(StarTokens.INK, StarTokens.sp(context, 13.5f), StarTokens.MEDIUM);
        descPaint = StarTokensText.of(StarTokens.alpha(0xFFCECCE4, 0.84f), StarTokens.sp(context, 11f), StarTokens.SANS);
        tagPaint = StarTokensText.of(StarTokens.BRAND_PALE, StarTokens.sp(context, 8.5f), StarTokens.MEDIUM);
        statusPaint = StarTokensText.of(StarTokens.BRAND_SOFT, StarTokens.sp(context, 9.5f), StarTokens.SANS);
        pillPaint = StarTokensText.of(StarTokens.BRAND_PALE, StarTokens.sp(context, 12.5f), StarTokens.BOLD);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
    }

    private float dp(float v) { return v * density; }

    public void bind(MenuController menuController, MenuItem menuItem, MenuItem boundAction,
                     AccentPalette palette, boolean motion, Host cardHost) {
        this.controller = menuController;
        this.item = menuItem;
        this.inputAction = boundAction;
        this.accent = palette;
        this.motionEnabled = motion;
        this.host = cardHost;
        this.descWidth = -1;
        this.descLayout = null;
        removeAllViews();
        control = null;
        inputActionButton = null;
        forbiddenButton = null;
        loginButton = null;
        ruleButton = null;
        ItemType type = menuItem.type();
        if (type == ItemType.TOGGLE) {
            GlassSwitch sw = new GlassSwitch(context);
            sw.setAccent(accent.accent, accent.bright);
            sw.setMotionEnabled(motion);
            sw.setListener(new GlassSwitch.Listener() {
                @Override
                public void onToggle(GlassSwitch view) {
                    controller.requestToggle(item);
                }
            });
            control = sw;
        } else if (type == ItemType.SLIDER) {
            GlassSlider slider = new GlassSlider(context);
            slider.bind(menuItem);
            slider.setAccent(accent.accent, accent.bright);
            slider.setListener(new GlassSlider.Listener() {
                @Override
                public void onValueChanging(GlassSlider view, double value) {
                    sliderDisplay = value;
                    controller.previewSlider(item, value);
                    invalidate();
                }
                @Override
                public void onValueCommitted(GlassSlider view, double value) {
                    controller.requestSliderCommit(item, value);
                }
            });
            control = slider;
        } else if (type == ItemType.CHOICE) {
            SegmentedControl seg = new SegmentedControl(context);
            seg.setAccent(accent.accent, accent.bright, accent.glow, accent.soft);
            seg.setMotionEnabled(motion);
            seg.setOptions(menuItem.options(), String.valueOf(controller.valueOf(menuItem)));
            seg.setListener(new SegmentedControl.Listener() {
                @Override
                public void onSelected(SegmentedControl view, String value) {
                    controller.requestChoice(item, value);
                }
            });
            control = seg;
        } else if (type == ItemType.INPUT) {
            GlassInput input = new GlassInput(context);
            input.setAccent(accent.accent);
            input.setMotionEnabled(motion);
            input.setHint(menuItem.placeholder());
            input.setMaxLength(menuItem.maxLength());
            input.setFieldValue(controller.draftValue(menuItem));
            input.setListener(new GlassInput.Listener() {
                @Override
                public void onTextChanged(GlassInput view, String text) {
                    controller.updateDraft(item, text);
                }
                @Override
                public void onFocusChanged(GlassInput view, boolean focused) {
                    if (focused) controller.setFocusedInput(item.id());
                    else controller.clearFocusedInput(item.id());
                    if (host != null) host.onCardFocus(FeatureCardView.this, item, focused);
                }
            });
            control = input;
            if (boundAction != null) {
                GlassButton actionButton = new GlassButton(context);
                actionButton.setLabel(boundAction.buttonLabel());
                actionButton.setTone(boundAction.tone());
                actionButton.setListener(new GlassButton.Listener() {
                    @Override
                    public void onClick(GlassButton view) {
                        if (host != null) host.onCardAction(FeatureCardView.this, inputAction);
                    }
                });
                inputActionButton = actionButton;
            }
        } else if (type == ItemType.DROPDOWN) {
            GlassDropdown dropdown = new GlassDropdown(context);
            dropdown.setAccent(accent.accent, accent.bright);
            dropdown.setMotionEnabled(motion);
            dropdown.setOptions(menuItem.options(), controller.draftValue(menuItem));
            dropdown.setListener(new GlassDropdown.Listener() {
                @Override
                public void onSelected(GlassDropdown view, String value) {
                    controller.updateDropdownDraft(item, value);
                }
            });
            control = dropdown;
            if (boundAction != null) {
                GlassButton actionButton = new GlassButton(context);
                actionButton.setLabel(boundAction.buttonLabel());
                actionButton.setTone(boundAction.tone());
                actionButton.setListener(new GlassButton.Listener() {
                    @Override
                    public void onClick(GlassButton view) {
                        if (host != null) host.onCardAction(FeatureCardView.this, inputAction);
                    }
                });
                inputActionButton = actionButton;
            }
        } else if (type == ItemType.ACTION) {
            GlassButton button = new GlassButton(context);
            button.setLabel(menuItem.buttonLabel());
            button.setTone(menuItem.tone());
            button.setListener(new GlassButton.Listener() {
                @Override
                public void onClick(GlassButton view) {
                    if (host != null) host.onCardAction(FeatureCardView.this, item);
                }
            });
            control = button;
        }
        if (control != null) {
            addView(control);
        }
        if (inputActionButton != null) {
            addView(inputActionButton);
        }
        if (menuItem.type() != ItemType.NOTE) {
            forbiddenButton = new GlassButton(context);
            forbiddenButton.setLabel(context.getString(R.string.menu_forbidden));
            forbiddenButton.setInteractive(false);
            forbiddenButton.setVisibility(View.GONE);
            addView(forbiddenButton);

            loginButton = new GlassButton(context);
            loginButton.setLabel(context.getString(R.string.menu_login_unlock));
            loginButton.setListener(new GlassButton.Listener() {
                @Override
                public void onClick(GlassButton view) {
                    if (host != null) host.onLoginRequested();
                }
            });
            loginButton.setVisibility(View.GONE);
            addView(loginButton);

            ruleButton = new GlassButton(context);
            ruleButton.setLabel(context.getString(R.string.menu_rule_button_vip));
            ruleButton.setListener(new GlassButton.Listener() {
                @Override
                public void onClick(GlassButton view) {
                    if (host == null || item == null || controller == null) return;
                    FeatureRule rule = controller.featureRule(item);
                    if (rule.isPoints()) host.onPointsUnlockRequested(FeatureCardView.this, item);
                    else host.onRuleHintRequested(FeatureCardView.this, item);
                }
            });
            ruleButton.setVisibility(View.GONE);
            addView(ruleButton);
        }
        sliderDisplay = valueAsDouble(controller.valueOf(menuItem));
        setContentDescription(menuItem.label() + " " + menuItem.description());
        refresh(false);
    }

    public MenuItem item() { return item; }

    /** 竖屏（单列整行卡片）时角标改到卡片左上角独立一行，避免挤占标题宽度。 */
    void setPortrait(boolean value) {
        if (portrait == value) return;
        portrait = value;
        requestLayout();
        invalidate();
    }

    public boolean handlesItem(String itemId) {
        return (item != null && item.id().equals(itemId))
                || (inputAction != null && inputAction.id().equals(itemId));
    }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (control instanceof GlassSwitch) ((GlassSwitch) control).setMotionEnabled(value);
        if (control instanceof SegmentedControl) ((SegmentedControl) control).setMotionEnabled(value);
        if (control instanceof GlassInput) ((GlassInput) control).setMotionEnabled(value);
        if (control instanceof GlassDropdown) ((GlassDropdown) control).setMotionEnabled(value);
        if (!value) {
            if (sweepAnim != null) { sweepAnim.cancel(); sweepAnim = null; }
            sweep = 0f;
            pressed = false;
        }
        updateActivePulse();
        invalidate();
    }

    public void refresh(boolean animate) {
        if (controller == null || item == null) return;
        boolean wasGameStopped = gameStopped;
        boolean wasLoginLocked = loginLocked;
        boolean wasRuleLocked = ruleLocked;
        boolean wasPolicyDisabled = policyDisabled;
        boolean wasVersionBlocked = versionBlocked;
        gameStopped = controller.isGameStopped();
        policyDisabled = controller.isItemForbiddenByPolicy(item);
        versionBlocked = controller.isItemVersionBlocked(item);
        loginLocked = controller.isItemLoginLocked(item);
        ruleLocked = controller.isItemRuleLocked(item);
        available = controller.isAvailable(item);
        busy = controller.isBusy(item.id());
        Object value = controller.valueOf(item);
        if (item.type() == ItemType.TOGGLE && control instanceof GlassSwitch) {
            GlassSwitch sw = (GlassSwitch) control;
            sw.setChecked(Boolean.TRUE.equals(value), animate && !firstBind);
            sw.setBusy(busy);
            sw.setInteractive(available);
        } else if (item.type() == ItemType.SLIDER && control instanceof GlassSlider) {
            GlassSlider slider = (GlassSlider) control;
            double v = valueAsDouble(value);
            if (!controller.isBusy(item.id())) {
                slider.setValue(v, false);
                sliderDisplay = v;
            }
            slider.setBusy(busy);
            slider.setInteractive(available);
        } else if (item.type() == ItemType.CHOICE && control instanceof SegmentedControl) {
            SegmentedControl seg = (SegmentedControl) control;
            seg.setSelected(String.valueOf(value), animate && !firstBind);
            seg.setBusy(busy);
            seg.setInteractive(available);
        } else if (item.type() == ItemType.INPUT && control instanceof GlassInput) {
            GlassInput input = (GlassInput) control;
            input.setInteractive(available);
            if (!input.isFocused()) {
                input.setFieldValue(controller.draftValue(item));
            }
        } else if (item.type() == ItemType.DROPDOWN && control instanceof GlassDropdown) {
            GlassDropdown dropdown = (GlassDropdown) control;
            dropdown.setSelected(controller.draftValue(item));
            dropdown.setBusy(busy);
            dropdown.setInteractive(available);
        } else if (item.type() == ItemType.ACTION && control instanceof GlassButton) {
            GlassButton button = (GlassButton) control;
            button.setBusy(busy);
            button.setInteractive(available);
        }
        if (inputAction != null && inputActionButton != null) {
            inputActionButton.setBusy(controller.isBusy(inputAction.id()));
            inputActionButton.setInteractive(controller.isAvailable(inputAction));
        }
        boolean forbidden = isForbiddenRow();
        boolean locked = isLoginLockedRow();
        boolean ruleRow = isRuleLockedRow();
        boolean versionRow = isVersionBlockedRow();
        boolean special = forbidden || locked || ruleRow || versionRow;
        if (ruleRow && ruleButton != null) {
            FeatureRule rule = controller.featureRule(item);
            ruleButton.setLabel(ruleButtonLabel(rule));
        }
        if (forbiddenButton != null) {
            forbiddenButton.setLabel(versionRow
                    ? controller.itemVersionBlockLabel(item)
                    : context.getString(R.string.menu_forbidden));
        }
        if (control != null) control.setVisibility(special ? View.GONE : View.VISIBLE);
        if (inputActionButton != null) inputActionButton.setVisibility(special ? View.GONE : View.VISIBLE);
        if (forbiddenButton != null) forbiddenButton.setVisibility((forbidden || versionRow) ? View.VISIBLE : View.GONE);
        if (loginButton != null) loginButton.setVisibility(locked ? View.VISIBLE : View.GONE);
        if (ruleButton != null) ruleButton.setVisibility(ruleRow ? View.VISIBLE : View.GONE);
        if (wasGameStopped != gameStopped || wasLoginLocked != loginLocked
                || wasRuleLocked != ruleLocked || wasPolicyDisabled != policyDisabled
                || wasVersionBlocked != versionBlocked) requestLayout();
        updateActivePulse();
        firstBind = false;
        invalidate();
    }

    private void updateActivePulse() {
        boolean should = motionEnabled && isAttachedToWindow() && isShown()
                && available && !busy && !isStatusError() && isActive();
        if (should) startActivePulse(); else stopActivePulse();
    }

    private void startActivePulse() {
        if (activePulseAnim != null) return;
        activePulseAnim = ValueAnimator.ofFloat(0f, 1f);
        activePulseAnim.setDuration(1800L);
        activePulseAnim.setRepeatCount(ValueAnimator.INFINITE);
        activePulseAnim.setRepeatMode(ValueAnimator.REVERSE);
        activePulseAnim.setInterpolator(new AccelerateDecelerateInterpolator());
        activePulseAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                activePulse = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        activePulseAnim.start();
    }

    private void stopActivePulse() {
        if (activePulseAnim != null) {
            activePulseAnim.cancel();
            activePulseAnim = null;
        }
        activePulse = 0f;
    }

    private double valueAsDouble(Object value) {
        if (value instanceof Number) return ((Number) value).doubleValue();
        if (item != null) {
            try { return Double.parseDouble(String.valueOf(value)); } catch (RuntimeException e) { return item.min(); }
        }
        return 0d;
    }

    private boolean isActive() {
        if (item == null) return false;
        Object value = controller.valueOf(item);
        if (item.type() == ItemType.TOGGLE) return Boolean.TRUE.equals(value);
        if (item.type() == ItemType.SLIDER) return valueAsDouble(value) > item.min();
        return false;
    }

    /** 后台停止游戏或取消该功能放行勾选后，非说明类功能项统一改成「标题 + 描述 + 禁止使用」。 */
    private boolean isForbiddenRow() {
        return (gameStopped || policyDisabled) && item != null && item.type() != ItemType.NOTE;
    }

    /** 版本不可用（待审核/审核未通过/已停用）：与停止游戏同框架的只读行，右侧提示「版本停用」，角标「当前不可用」。 */
    private boolean isVersionBlockedRow() {
        return !isForbiddenRow() && versionBlocked && item != null && item.type() != ItemType.NOTE;
    }

    /** 未登录且该功能需要账号（账号登录模式，或会员/定制/积分功能）：行内显示「登录解锁」。 */
    private boolean isLoginLockedRow() {
        return !isForbiddenRow() && !isVersionBlockedRow() && loginLocked
                && item != null && item.type() != ItemType.NOTE;
    }

    /** 已登录但会员等级 / 定制账号 / 积分解锁未满足：行内按规则锁定。 */
    private boolean isRuleLockedRow() {
        return !isForbiddenRow() && !isVersionBlockedRow() && ruleLocked
                && item != null && item.type() != ItemType.NOTE;
    }

    /** 竖屏行式卡片：角标放左上角单独一行，标题与描述占满可用宽度。 */
    private boolean cornerTag() {
        return portrait && isRowLayout() && tagText() != null;
    }

    private GlassButton rowButton() {
        if (isForbiddenRow() || isVersionBlockedRow()) return forbiddenButton;
        if (isLoginLockedRow()) return loginButton;
        if (isRuleLockedRow()) return ruleButton;
        return null;
    }

    private String ruleBadgeText(FeatureRule rule) {
        if (rule != null && rule.isVip()) return context.getString(R.string.menu_rule_badge_vip);
        if (rule != null && rule.isCustom()) return context.getString(R.string.menu_rule_badge_custom);
        if (rule != null && rule.isPoints()) {
            return rule.isPermanent()
                    ? context.getString(R.string.menu_rule_badge_points_permanent, rule.pointsCost())
                    : context.getString(R.string.menu_rule_badge_points_day, rule.pointsCost());
        }
        return context.getString(R.string.menu_login_badge);
    }

    private String ruleButtonLabel(FeatureRule rule) {
        if (rule != null && rule.isVip()) return context.getString(R.string.menu_rule_button_vip);
        if (rule != null && rule.isCustom()) return context.getString(R.string.menu_rule_button_custom);
        return context.getString(R.string.menu_rule_button_points);
    }

    private boolean isSpecialRow() {
        return isForbiddenRow() || isVersionBlockedRow() || isLoginLockedRow() || isRuleLockedRow();
    }

    private String statusText() {
        if (item == null) return null;
        if (isForbiddenRow() || isVersionBlockedRow() || isLoginLockedRow() || isRuleLockedRow()) return null;
        if (controller.statusOf(item.id()) == ItemStatus.ERROR) {
            return context.getString(R.string.menu_retry_error);
        }
        if (!available) {
            String blocked = controller.blockedReason(item);
            if (blocked != null && !blocked.isEmpty()) return blocked;
            return item.unavailableReason() == null || item.unavailableReason().isEmpty()
                    ? context.getString(R.string.menu_unavailable) : item.unavailableReason();
        }
        return null;
    }

    private boolean isStatusError() {
        return controller != null && item != null && !busy
                && controller.statusOf(item.id()) == ItemStatus.ERROR;
    }

    private boolean isStatusUnavailable() {
        return !busy && !available;
    }

    private String tagText() {
        if (item == null) return null;
        if (isForbiddenRow()) return null;
        if (isVersionBlockedRow()) return context.getString(R.string.menu_unavailable);
        if (isLoginLockedRow() || isRuleLockedRow()) {
            return ruleBadgeText(controller == null ? null : controller.featureRule(item));
        }
        if (item.type() == ItemType.NOTE) {
            return item.badge() == null || item.badge().isEmpty() ? null : item.badge();
        }
        if (item.tag() != null && !item.tag().isEmpty()) return item.tag();
        if (!available && (item.badge() == null || item.badge().isEmpty())) {
            return context.getString(R.string.menu_unavailable);
        }
        return item.badge();
    }

    private boolean tagMuted() {
        if (isVersionBlockedRow()) return true;
        if (isLoginLockedRow() || isRuleLockedRow()) return false;
        return item != null && (item.type() == ItemType.NOTE || (!available && (item.tag() == null || item.tag().isEmpty())));
    }

    private boolean isRowLayout() {
        ItemType type = item.type();
        return isForbiddenRow() || isVersionBlockedRow() || isLoginLockedRow() || isRuleLockedRow()
                || type == ItemType.TOGGLE || type == ItemType.ACTION || type == ItemType.NOTE;
    }

    private static final float PAD = 14f;

    private float textLeft() {
        return dp(PAD);
    }

    private int textWidthFor(int width) {
        float right = width - dp(PAD);
        GlassButton rowBtn = rowButton();
        if (rowBtn != null) {
            right -= rowBtn.getMeasuredWidth() + dp(10f);
        } else if (isRowLayout() && control != null) {
            int controlWidth = control.getMeasuredWidth();
            right -= controlWidth + dp(10f);
        } else if (item.type() == ItemType.SLIDER) {
            right -= dp(62f) + dp(8f);
        } else if ((item.type() == ItemType.INPUT || item.type() == ItemType.DROPDOWN) && inputActionButton != null) {
            right -= inputActionButton.getMeasuredWidth() + dp(10f);
        }
        return Math.max((int) dp(60f), (int) (right - textLeft()));
    }

    private void ensureDescLayout(int width) {
        int textWidth = textWidthFor(width);
        if (textWidth == descWidth && descLayout != null) return;
        descWidth = textWidth;
        CharSequence text = item == null || item.description() == null ? "" : item.description();
        if (text.length() == 0) {
            descLayout = null;
            return;
        }
        descLayout = TextLayouts.build(text, descPaint, textWidth, 1, 1.18f);
    }

    private float statusHeight() {
        return statusText() == null ? 0f : dp(15f);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (item == null) {
            setMeasuredDimension(width, (int) dp(64f));
            return;
        }
        if ((isForbiddenRow() || isVersionBlockedRow()) && forbiddenButton != null) {
            float btnMaxW = isVersionBlockedRow() ? dp(112f) : dp(78f);
            forbiddenButton.measure(
                    MeasureSpec.makeMeasureSpec((int) btnMaxW, MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec((int) dp(34f), MeasureSpec.EXACTLY));
        }
        if (isLoginLockedRow() && loginButton != null) {
            loginButton.measure(
                    MeasureSpec.makeMeasureSpec((int) dp(112f), MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec((int) dp(34f), MeasureSpec.EXACTLY));
        }
        if (isRuleLockedRow() && ruleButton != null) {
            ruleButton.measure(
                    MeasureSpec.makeMeasureSpec((int) dp(112f), MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec((int) dp(34f), MeasureSpec.EXACTLY));
        }
        if (inputActionButton != null) {
            inputActionButton.measure(
                    MeasureSpec.makeMeasureSpec((int) dp(78f), MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec((int) dp(34f), MeasureSpec.EXACTLY));
        }
        if (rowButton() == null && isRowLayout() && control != null) {
            int cwSpec = MeasureSpec.makeMeasureSpec(Math.max(0, width - (int) (textLeft() + dp(PAD))),
                    MeasureSpec.AT_MOST);
            int chSpec = MeasureSpec.makeMeasureSpec((int) dp(44f), MeasureSpec.AT_MOST);
            control.measure(cwSpec, chSpec);
        }
        ensureDescLayout(width);
        float descHeight = descLayout == null ? 0f : descLayout.getHeight();
        float textHeight = dp(18f) + (descHeight > 0 ? dp(3f) + descHeight : 0f) + statusHeight();
        if (isRowLayout()) {
            int height;
            if (cornerTag()) {
                float body = Math.max(textHeight, dp(34f));
                height = (int) Math.ceil(dp(8f) + dp(15f) + dp(5f) + body + dp(10f));
            } else {
                float rowHeight = Math.max(textHeight, dp(44f));
                height = (int) Math.ceil(dp(11f) * 2f + rowHeight);
            }
            setMeasuredDimension(width, Math.max(height, (int) dp(66f)));
        } else {
            float headerHeight = textHeight;
            int controlHeight = (int) dp(44f);
            if (control != null) {
                control.measure(MeasureSpec.makeMeasureSpec(width - (int) dp(PAD * 2f), MeasureSpec.EXACTLY),
                        MeasureSpec.makeMeasureSpec(controlHeight, MeasureSpec.EXACTLY));
            }
            int height = (int) Math.ceil(dp(13f) + headerHeight + dp(10f) + controlHeight + dp(12f));
            setMeasuredDimension(width, height);
        }
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (item == null) return;
        int width = getWidth();
        int height = getHeight();
        if (isRowLayout()) {
            View rightControl = rowButton() != null ? rowButton() : control;
            if (rightControl == null) return;
            int cw = rightControl.getMeasuredWidth();
            int ch = rightControl.getMeasuredHeight();
            int left = width - (int) dp(PAD) - cw;
            int top = (height - ch) / 2;
            rightControl.layout(left, top, left + cw, top + ch);
        } else {
            float descHeight = descLayout == null ? 0f : descLayout.getHeight();
            float textHeight = dp(18f) + (descHeight > 0 ? dp(3f) + descHeight : 0f) + statusHeight();
            float headerHeight = textHeight;
            int left = (int) dp(PAD);
            int top = (int) Math.ceil(dp(13f) + headerHeight + dp(10f));
            if (control != null) {
                control.layout(left, top, left + control.getMeasuredWidth(), top + control.getMeasuredHeight());
            }
            if (inputActionButton != null) {
                int bw = inputActionButton.getMeasuredWidth();
                int bh = inputActionButton.getMeasuredHeight();
                int bLeft = width - (int) dp(PAD) - bw;
                int bTop = (int) Math.round(dp(13f));
                inputActionButton.layout(bLeft, bTop, bLeft + bw, bTop + bh);
            }
        }
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        if (ev.getActionMasked() == MotionEvent.ACTION_DOWN && !isSpecialRow()) {
            startSweep();
        }
        return super.dispatchTouchEvent(ev);
    }

    private void startSweep() {
        if (!motionEnabled) return;
        if (sweepAnim != null) sweepAnim.cancel();
        sweepAnim = ValueAnimator.ofFloat(0f, 1f);
        sweepAnim.setDuration(620L);
        sweepAnim.setInterpolator(new DecelerateInterpolator(1.4f));
        sweepAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                sweep = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        sweepAnim.start();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (item == null || !available || busy) return false;
        boolean clickable = item.type() == ItemType.TOGGLE || item.type() == ItemType.ACTION;
        if (!clickable) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downInside = true;
                pressed = true;
                invalidate();
                return true;
            case MotionEvent.ACTION_MOVE:
                boolean inside = event.getX() >= 0 && event.getX() <= getWidth()
                        && event.getY() >= 0 && event.getY() <= getHeight();
                if (pressed != inside) { pressed = inside; invalidate(); }
                return true;
            case MotionEvent.ACTION_UP:
                boolean click = downInside && pressed;
                downInside = false;
                pressed = false;
                invalidate();
                if (click) performClick();
                return true;
            case MotionEvent.ACTION_CANCEL:
                downInside = false;
                pressed = false;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    @Override
    public boolean performClick() {
        super.performClick();
        if (item == null || !available || busy) return false;
        if (item.type() == ItemType.TOGGLE) {
            controller.requestToggle(item);
        } else if (item.type() == ItemType.ACTION) {
            if (host != null) host.onCardAction(this, item);
        }
        return true;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (item == null) return;
        int width = getWidth();
        int height = getHeight();
        float radius = dp(20f);
        cardRect.set(0f, 0f, width, height);
        boolean forbidden = isForbiddenRow();
        boolean locked = isLoginLockedRow() || isRuleLockedRow() || isVersionBlockedRow();
        boolean specialRow = forbidden || locked;
        boolean active = isActive() && !specialRow;
        boolean error = isStatusError() && !specialRow;

        int save = canvas.save();
        if (!available && !specialRow) {
            save = canvas.saveLayerAlpha(0f, 0f, width, height, 163, Canvas.ALL_SAVE_FLAG);
        }
        float scale = pressed ? 0.985f : 1f;
        canvas.scale(scale, scale, width / 2f, height / 2f);

        paint.setShader(null);
        if (error) paint.setColor(StarTokens.alpha(StarTokens.DANGER, 0.14f));
        else if (active) paint.setColor(StarTokens.alpha(accent.accent, 0.18f));
        else if (busy) paint.setColor(StarTokens.alpha(accent.accent, 0.14f));
        else paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.055f));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(0f, 0f, 0f, dp(22f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.07f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setShader(null);
        paint.setAlpha(255);

        if (error) {
            borderPaint.setColor(StarTokens.alpha(StarTokens.DANGER, 0.60f));
        } else if (active) {
            float alpha = activePulseAnim != null ? 0.46f + 0.28f * activePulse : 0.58f;
            borderPaint.setColor(StarTokens.alpha(accent.bright, alpha));
        } else if (busy) {
            borderPaint.setColor(StarTokens.alpha(accent.bright, 0.58f));
        } else {
            borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.13f));
        }
        float borderStroke = dp(1f);
        borderPaint.setStrokeWidth(borderStroke);
        float borderInset = borderStroke / 2f;
        borderRect.set(cardRect.left + borderInset, cardRect.top + borderInset,
                cardRect.right - borderInset, cardRect.bottom - borderInset);
        float borderRadius = Math.max(0f, radius - borderInset);
        canvas.drawRoundRect(borderRect, borderRadius, borderRadius, borderPaint);

        float descHeight = descLayout == null ? 0f : descLayout.getHeight();
        float textHeight = dp(18f) + (descHeight > 0 ? dp(3f) + descHeight : 0f) + statusHeight();
        boolean corner = cornerTag();
        float textTop = isRowLayout()
                ? (corner ? dp(28f) : (height - textHeight) / 2f)
                : dp(13f);

        paint.setAlpha(255);
        // text block
        float tx = textLeft();
        float titleBaseline = textTop - titlePaint.ascent();
        String title = item.label();
        String tag = tagText();
        float maxTitleWidth = width - tx - dp(PAD);
        if (!specialRow && inputActionButton != null) {
            maxTitleWidth -= inputActionButton.getMeasuredWidth() + dp(10f);
        }
        if (tag != null && !corner) {
            float tagWidth = tagPaint.measureText(tag) + dp(10f);
            maxTitleWidth -= tagWidth + dp(6f);
        }
        if (!specialRow && item.type() == ItemType.SLIDER) {
            maxTitleWidth -= dp(62f) + dp(8f);
        }
        GlassButton rowBtn = rowButton();
        if (rowBtn != null) {
            maxTitleWidth -= rowBtn.getMeasuredWidth() + dp(10f);
        } else if (isRowLayout() && control != null) {
            maxTitleWidth -= control.getMeasuredWidth() + dp(10f);
        }
        CharSequence titleText = TextUtils.ellipsize(title, titlePaint, Math.max(dp(20f), maxTitleWidth),
                TextUtils.TruncateAt.END);
        titlePaint.setColor(0xFFFBF9FF);
        canvas.drawText(titleText, 0, titleText.length(), tx, titleBaseline, titlePaint);
        float titleWidth = titlePaint.measureText(titleText, 0, titleText.length());
        if (tag != null) {
            float tagWidth = tagPaint.measureText(tag) + dp(10f);
            float tagLeft = corner ? tx : tx + titleWidth + dp(6f);
            float tagTop = corner ? dp(8f) : textTop + dp(1f);
            RectF tagRect = new RectF(tagLeft, tagTop, tagLeft + tagWidth, tagTop + dp(15f));
            float tagRadius = dp(6f);
            paint.setShader(null);
            if (tagMuted()) {
                paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.05f));
                borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.11f));
                tagPaint.setColor(StarTokens.INK_3);
            } else {
                paint.setColor(StarTokens.alpha(accent.accent, 0.14f));
                borderPaint.setColor(StarTokens.alpha(accent.bright, 0.2f));
                tagPaint.setColor(accent.bright);
            }
            canvas.drawRoundRect(tagRect, tagRadius, tagRadius, paint);
            canvas.drawRoundRect(tagRect, tagRadius, tagRadius, borderPaint);
            float tagBaseline = tagRect.centerY() - (tagPaint.descent() + tagPaint.ascent()) / 2f;
            canvas.drawText(tag, tagRect.left + dp(5f), tagBaseline, tagPaint);
        }

        float descTop = textTop + dp(18f) + (descHeight > 0 ? dp(3f) : 0f);
        if (descLayout != null) {
            canvas.save();
            canvas.translate(tx, descTop);
            descLayout.draw(canvas);
            canvas.restore();
        }
        String status = statusText();
        if (status != null) {
            float statusTop = descTop + descHeight + dp(3f);
            int color = isStatusError() ? StarTokens.DANGER_STRONG
                    : (isStatusUnavailable() ? StarTokens.INK_3 : accent.bright);
            statusPaint.setColor(color);
            float maxStatusWidth = width - tx - dp(PAD);
            if (isRowLayout() && control != null) {
                maxStatusWidth -= control.getMeasuredWidth() + dp(10f);
            }
            if (inputActionButton != null) {
                maxStatusWidth -= inputActionButton.getMeasuredWidth() + dp(10f);
            }
            CharSequence statusText = TextUtils.ellipsize(status, statusPaint, Math.max(dp(20f), maxStatusWidth),
                    TextUtils.TruncateAt.END);
            float statusBaseline = statusTop - statusPaint.ascent();
            canvas.drawText(statusText, 0, statusText.length(), tx, statusBaseline, statusPaint);
        }

        // slider value pill
        if (item.type() == ItemType.SLIDER && !specialRow) {
            String valueText = MenuStateMachine.formatSlider(item, sliderDisplay);
            float pillW = Math.max(dp(58f), pillPaint.measureText(valueText) + dp(18f));
            float pillH = dp(30f);
            float pillRight = width - dp(PAD);
            float pillTop = (isRowLayout() ? (height - pillH) / 2f : dp(13f));
            pillRect.set(pillRight - pillW, pillTop, pillRight, pillTop + pillH);
            float pillRadius = dp(12f);
            paint.setAlpha(255); paint.setShader(new LinearGradient(pillRect.left, pillRect.top, pillRect.right, pillRect.bottom,
                    new int[] { accent.soft, StarTokens.alpha(0xFFFFFFFF, 0.1f) },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(pillRect, pillRadius, pillRadius, paint);
            paint.setShader(null);
            borderPaint.setColor(accent.glow);
            canvas.drawRoundRect(pillRect, pillRadius, pillRadius, borderPaint);
            pillPaint.setColor(accent.bright);
            float baseline = pillRect.centerY() - (pillPaint.descent() + pillPaint.ascent()) / 2f;
            float px = pillRect.centerX() - pillPaint.measureText(valueText) / 2f;
            canvas.drawText(valueText, px, baseline, pillPaint);
        }

        // press sweep
        if (sweep > 0f && sweep < 1f) {
            clipPath.reset();
            clipPath.addRoundRect(cardRect, radius, radius, Path.Direction.CW);
            canvas.save();
            canvas.clipPath(clipPath);
            float bandX = -width * 0.85f + sweep * width * 1.7f;
            float bandW = width * 0.42f;
            paint.setAlpha(255); paint.setShader(new LinearGradient(bandX, 0f, bandX + bandW, height * 0.6f,
                    new int[] { 0x00FFFFFF, StarTokens.alpha(0xFFFFFFFF, 0.10f), 0x00FFFFFF },
                    new float[] { 0f, 0.5f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRect(0f, 0f, width, height, paint);
            paint.setShader(null);
            canvas.restore();
        }

        canvas.restoreToCount(save);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        updateActivePulse();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        stopActivePulse();
        if (sweepAnim != null) { sweepAnim.cancel(); sweepAnim = null; }
    }

    @Override
    protected void onVisibilityChanged(View changedView, int visibility) {
        super.onVisibilityChanged(changedView, visibility);
        updateActivePulse();
    }

    private static final class StarTokensText {
        static TextPaint of(int color, float size, android.graphics.Typeface typeface) {
            TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
            p.setColor(color);
            p.setTextSize(size);
            p.setTypeface(typeface);
            return p;
        }
    }
}
