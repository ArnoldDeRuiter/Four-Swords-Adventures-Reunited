package reunited.companion

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Typeface
import android.media.AudioAttributes
import android.os.Build
import android.os.SystemClock
import android.os.VibrationAttributes
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.Choreographer
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.View
import android.view.WindowInsets
import kotlin.math.hypot
import kotlin.math.min

/** Shows the player's GBA, with buttons to touch around it. */
class GameView(context: Context, private val askAddress: () -> Unit) : View(context), Choreographer.FrameCallback {
    var address = ""
    private val picture = Bitmap.createBitmap(240, 160, Bitmap.Config.ARGB_8888)
    private var seen = 0
    private var status = -1
    private var player = -1
    private val kept = context.getSharedPreferences("screen", Context.MODE_PRIVATE)
    private var whole = kept.getBoolean("whole", false) // Every dot equally large, instead of as large as it fits
    private var smooth = kept.getBoolean("smooth", false)
    private var withTv = kept.getBoolean("tv", false) // The TV's picture and sound too
    private var fastTv = kept.getBoolean("fastTv", false)
    private val tvPicture = Bitmap.createBitmap(640, 480, Bitmap.Config.ARGB_8888)
    private var tvSeen = 0
    private var inUse = false // The GBA shows more than that one should look at the TV
    private val tvShown = RectF()
    private var choicesUntil = 0L // A tap on the picture shows what can be chosen, for a while

    private val vibrator = if (Build.VERSION.SDK_INT >= 31) context.getSystemService(VibratorManager::class.java)?.defaultVibrator
        else @Suppress("DEPRECATION") (context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator)
    private var shakes = false
    private var alwaysShakes = kept.getBoolean("alwaysShakes", false) // Even if Android has vibration turned off for games

    private var touched = 0
    private var controller = 0 // Its buttons
    private var sticks = 0
    private var showsButtons = true
    private var fingers = false // On the screen now
    private var waking = false // These fingers only brought the buttons back
    private var lastTouch = SystemClock.uptimeMillis()
    private var opacity = 255 // Of the buttons, which would burn into an OLED screen that nobody touches
    private var asStick = kept.getBoolean("stick", false) // A stick to drag instead of the directional pad
    private var stickFinger = -1 // It keeps the stick until it's lifted, however far it goes
    private var stickX = 0f // Where that finger is, from the middle
    private var stickY = 0f

    private class Button(val key: Int, val name: String, val place: RectF, val round: Boolean) {
        fun near(x: Float, y: Float): Boolean {
            val more = min(place.width(), place.height()) * 0.25f // Thumbs are large
            return if (round) hypot(x - place.centerX(), y - place.centerY()) < place.width() / 2 + more
            else x > place.left - more && x < place.right + more && y > place.top - more && y < place.bottom + more
        }
    }

    private var buttons = emptyList<Button>()
    private val cross = RectF()
    private val switchPlace = RectF() // Changes between pad and stick
    private val shown = RectF()
    private val addressPlace = RectF()
    private var room = RectF()

    private val dots = Paint()
    private val tvDots = Paint()
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD }

    init {
        isHapticFeedbackEnabled = true
        Native.watch(withTv, fastTv)
    }

    fun resume() {
        lastTouch = SystemClock.uptimeMillis()
        Choreographer.getInstance().postFrameCallback(this)
    }
    fun pause() {
        Choreographer.getInstance().removeFrameCallback(this)
        shake(false)
        touched = 0; controller = 0; sticks = 0; stickFinger = -1; fingers = false; waking = false
        tell()
    }

    override fun doFrame(time: Long) {
        Choreographer.getInstance().postFrameCallback(this)
        fade()
        val number = Native.picture(picture, seen)
        val tvNumber = if (withTv) Native.tvPicture(tvPicture, tvSeen) else tvSeen
        val inUseNow = Native.inUse()
        val statusNow = Native.status()
        val playerNow = Native.player()
        shake(status == Native.PLAYING && Native.shakes())
        val choicesGone = choicesUntil != 0L && SystemClock.uptimeMillis() > choicesUntil
        if (choicesGone) choicesUntil = 0
        if (number == seen && tvNumber == tvSeen && inUseNow == inUse && statusNow == status && playerNow == player && !choicesGone) return
        val arranges = withTv && inUseNow != inUse
        seen = number; tvSeen = tvNumber; inUse = inUseNow; status = statusNow; player = playerNow
        if (arranges) arrange()
        invalidate()
    }

    private fun fade() {
        val now = SystemClock.uptimeMillis()
        if (fingers) lastTouch = now
        val opacityNow = 255 - ((now - lastTouch - FADES_AFTER) * 255 / FADES_FOR).coerceIn(0, 255).toInt()
        if (opacityNow == opacity) return
        opacity = opacityNow
        if (showsButtons) invalidate()
    }

    private fun shake(on: Boolean) {
        if (on == shakes) return
        shakes = on
        if (on) vibrate(2000) else vibrator?.cancel()
    }
    private fun vibrate(milliseconds: Long) { // Android only lets alarms through when games may not
        val effect = VibrationEffect.createOneShot(milliseconds, VibrationEffect.DEFAULT_AMPLITUDE)
        if (Build.VERSION.SDK_INT >= 33) vibrator?.vibrate(effect, VibrationAttributes.createForUsage(if (alwaysShakes) VibrationAttributes.USAGE_ALARM else VibrationAttributes.USAGE_MEDIA))
        else @Suppress("DEPRECATION") vibrator?.vibrate(effect, AudioAttributes.Builder().setUsage(if (alwaysShakes) AudioAttributes.USAGE_ALARM else AudioAttributes.USAGE_GAME).build())
    }

    // --- What can be chosen for the screen ---

    private fun choices(): List<Pair<String, () -> Unit>> = listOfNotNull(
        resources.getString(if (withTv) R.string.with_tv else R.string.gba_only) to { withTv = !withTv },
        if (withTv) resources.getString(if (fastTv) R.string.sixty else R.string.thirty) to { fastTv = !fastTv } else null,
        resources.getString(if (whole) R.string.even_dots else R.string.fill_screen) to { whole = !whole },
        resources.getString(if (smooth) R.string.smooth else R.string.sharp) to { smooth = !smooth },
        resources.getString(if (alwaysShakes) R.string.shake_always else R.string.shake_as_phone) to { alwaysShakes = !alwaysShakes; vibrate(200) },
    )
    private fun choicePlace(i: Int): RectF {
        val unit = min(room.width(), room.height())
        val gap = unit * 0.02f
        val count = choices().size
        val all = RectF(if (shown.isEmpty) tvShown else shown).apply { if (withTv) union(tvShown) }
        val across = if (all.width() / count < unit * 0.26f) 3 else count // In two rows where one gets too narrow
        val row = i / across
        val inRow = min(across, count - row * across)
        val w = min(unit * 0.3f, all.width() / across - gap)
        val left = all.centerX() - (w * inRow + gap * (inRow - 1)) / 2 + i % across * (w + gap)
        val bottom = all.bottom - unit * 0.04f - ((count - 1) / across - row) * unit * 0.12f
        return RectF(left, bottom - unit * 0.1f, left + w, bottom)
    }
    private fun choose(x: Float, y: Float) {
        if (choicesUntil != 0L) (choices().indices.firstOrNull { choicePlace(it).contains(x, y) })?.let { choices()[it].second() }
        Native.watch(withTv, fastTv)
        kept.edit().putBoolean("whole", whole).putBoolean("smooth", smooth).putBoolean("tv", withTv).putBoolean("fastTv", fastTv).putBoolean("alwaysShakes", alwaysShakes).apply()
        choicesUntil = SystemClock.uptimeMillis() + 4000
        arrange()
    }

    // --- Buttons ---

    private fun tell() = Native.hold(Buttons.sent(touched) or controller or sticks)

    fun controllerKey(key: Int, down: Boolean) {
        controller = if (down) controller or key else controller and key.inv()
        hideButtons()
        tell()
    }
    fun controllerSticks(held: Int) {
        sticks = held
        if (held != 0) hideButtons()
        tell()
    }
    private fun hideButtons() {
        if (!showsButtons) return
        showsButtons = false
        touched = 0; stickFinger = -1
        arrange()
    }

    override fun performClick() = super.performClick()
    override fun onTouchEvent(e: MotionEvent): Boolean {
        val begins = e.actionMasked == MotionEvent.ACTION_DOWN || e.actionMasked == MotionEvent.ACTION_POINTER_DOWN
        val x = e.getX(e.actionIndex)
        val y = e.getY(e.actionIndex)
        if (begins && status != Native.PLAYING && addressPlace.contains(x, y)) { performClick(); askAddress(); return true }
        val ends = e.actionMasked == MotionEvent.ACTION_UP || e.actionMasked == MotionEvent.ACTION_CANCEL
        val hidden = !showsButtons || opacity == 0
        fingers = !ends
        lastTouch = SystemClock.uptimeMillis()
        if (begins && hidden) {
            waking = true
            showsButtons = true
            fade()
            arrange()
        }
        if (waking) {
            if (ends) waking = false
            return true
        }
        if (begins && switchPlace.contains(x, y)) {
            asStick = !asStick
            stickFinger = -1
            kept.edit().putBoolean("stick", asStick).apply()
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY)
            invalidate()
            return true
        }
        val lifted = when (e.actionMasked) { MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> e.actionIndex; else -> -1 }
        if (begins && asStick && stickFinger < 0 && onPad(x, y)) stickFinger = e.getPointerId(e.actionIndex)
        if (e.actionMasked == MotionEvent.ACTION_CANCEL || (lifted >= 0 && e.getPointerId(lifted) == stickFinger)) stickFinger = -1
        var now = 0
        if (e.actionMasked != MotionEvent.ACTION_CANCEL)
            for (i in 0 until e.pointerCount) if (i != lifted) now = now or (if (e.getPointerId(i) == stickFinger) dragStick(e.getX(i), e.getY(i)) else keysAt(e.getX(i), e.getY(i)))
        if (begins && !onPad(x, y) && keysAt(x, y) == 0 && status == Native.PLAYING && (shown.contains(x, y) || (withTv && tvShown.contains(x, y)))) {
            performClick()
            choose(x, y)
        }
        if (now and touched.inv() and (if (stickFinger >= 0) DIRECTIONS.inv() else -1) != 0) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY)
        if (now != touched) { touched = now; tell(); invalidate() }
        return true
    }
    private fun onPad(x: Float, y: Float) = hypot(x - cross.centerX(), y - cross.centerY()) < cross.width() * 0.7f
    private fun directions(across: Float, down: Float, least: Float): Int { // Eight ways
        val far = hypot(across, down)
        return if (far < cross.width() * least) 0 else Buttons.toward(across / far, down / far, 0.38f)
    }
    private fun dragStick(x: Float, y: Float): Int {
        stickX = x - cross.centerX()
        stickY = y - cross.centerY()
        invalidate()
        return directions(stickX, stickY, 0.12f)
    }
    private fun keysAt(x: Float, y: Float): Int {
        if (!asStick && onPad(x, y)) return directions(x - cross.centerX(), y - cross.centerY(), 0.08f)
        return buttons.filter { it.near(x, y) }.fold(0) { all, b -> all or b.key }
    }

    // --- Where everything is ---

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = arrange()
    override fun onApplyWindowInsets(insets: WindowInsets): WindowInsets {
        if (android.os.Build.VERSION.SDK_INT >= 28) insets.displayCutout.let { c ->
            setPadding(c?.safeInsetLeft ?: 0, c?.safeInsetTop ?: 0, c?.safeInsetRight ?: 0, c?.safeInsetBottom ?: 0)
        }
        arrange()
        return insets
    }

    private fun arrange() {
        room = RectF(paddingLeft.toFloat(), paddingTop.toFloat(), (width - paddingRight).toFloat(), (height - paddingBottom).toFloat())
        if (room.width() <= 0 || room.height() <= 0) return
        val wide = room.width() > room.height()
        val side = if (wide && showsButtons) room.width() * 0.17f else 0f
        if (withTv) return arrangeWithTv(wide, side)
        val most = min((room.width() - side * 2) / 240, room.height() / 160)
        val scale = if (whole && most >= 1) most.toInt().toFloat() else most
        val w = 240 * scale
        val h = 160 * scale
        val left = room.centerX() - w / 2
        val top = if (wide || !showsButtons) room.centerY() - h / 2 else room.top + room.height() * 0.06f
        shown.set(left, top, left + w, top + h)
        if (wide) arrangeButtons(side, room.left + side / 2, room.right - side / 2, room.top, room.bottom)
        else arrangeButtons(room.width() * 0.42f, room.left + room.width() * 0.25f, room.right - room.width() * 0.25f, shown.bottom + room.height() * 0.03f, room.bottom - room.height() * 0.04f)
        val unit = min(room.width(), room.height())
        addressPlace.set(shown.centerX() - unit * 0.25f, shown.centerY() + unit * 0.12f, shown.centerX() + unit * 0.25f, shown.centerY() + unit * 0.24f)
        invalidate()
    }
    /** The TV's picture is large until something happens on the GBA. Then the GBA is, or both are if the phone is held upright. */
    private fun arrangeWithTv(wide: Boolean, side: Float) {
        fun fit(to: RectF, shape: Float, w: Float, h: Float, x: Float, y: Float) { // The largest of that shape in the middle
            val width = min(w, h * shape)
            to.set(x + (w - width) / 2, y + (h - width / shape) / 2, x + (w + width) / 2, y + (h + width / shape) / 2)
        }
        val w = room.width() - side * 2
        val unit = min(room.width(), room.height())
        if (wide) {
            if (inUse) {
                fit(shown, 1.5f, w, room.height(), room.left + side, room.top)
                val width = w * 0.26f // In the corner where the GBA shows the least
                tvShown.set(shown.right - width, shown.bottom - width * 0.75f, shown.right, shown.bottom)
            } else {
                fit(tvShown, 4f / 3, w, room.height(), room.left + side, room.top)
                shown.setEmpty() // It only says that one should look at the TV
            }
            arrangeButtons(side, room.left + side / 2, room.right - side / 2, room.top, room.bottom)
        } else {
            val below = if (showsButtons) room.width() * 0.62f else 0f
            val high = room.height() - below
            val tvHigh = min(room.width() * 0.75f, high * 0.53f)
            fit(tvShown, 4f / 3, w, tvHigh, room.left, room.top)
            fit(shown, 1.5f, w, min(room.width() / 1.5f, high - tvHigh), room.left, tvShown.bottom)
            arrangeButtons(room.width() * 0.42f, room.left + room.width() * 0.25f, room.right - room.width() * 0.25f, shown.bottom + room.height() * 0.01f, room.bottom - room.height() * 0.02f)
        }
        addressPlace.set(room.centerX() - unit * 0.25f, room.centerY() + unit * 0.12f, room.centerX() + unit * 0.25f, room.centerY() + unit * 0.24f)
        if (!wide) addressPlace.offset(0f, (tvShown.bottom + tvShown.top) / 2 - room.centerY())
        invalidate()
    }
    private fun arrangeButtons(most: Float, left: Float, right: Float, top: Float, bottom: Float) {
        val size = min(most, (bottom - top) / 1.8f) // L is above the pad and SELECT below it
        if (!showsButtons) {
            buttons = emptyList()
            cross.setEmpty()
            switchPlace.setEmpty()
            return
        }
        val middle = (top + bottom) / 2
        val half = size * 0.46f
        cross.set(left - half, middle - half, left + half, middle + half)
        val r = size * 0.21f
        fun round(key: Int, name: String, x: Float, y: Float) = Button(key, name, RectF(x - r, y - r, x + r, y + r), true)
        fun flat(key: Int, name: String, x: Float, y: Float, w: Float, h: Float) = Button(key, name, RectF(x - w / 2, y - h / 2, x + w / 2, y + h / 2), false)
        val shoulder = size * 0.3f
        val small = size * 0.2f
        val wide = room.width() > room.height()
        val switchX = if (wide) left else (left + right) / 2
        val switchY = middle + size * (if (wide) 0.6f else -0.3f)
        switchPlace.set(switchX - size * 0.12f, switchY - small / 2, switchX + size * 0.12f, switchY + small / 2)
        buttons = listOf(
            round(Buttons.A, "A", right + size * 0.24f, middle - size * 0.12f),
            round(Buttons.B, "B", right - size * 0.24f, middle + size * 0.12f),
            if (wide) flat(Buttons.FORMATION, "C", right - size * 0.24f, middle + size * 0.47f, size * 0.34f, small)
            else flat(Buttons.FORMATION, "C", (left + right) / 2, middle + size * 0.3f, size * 0.24f, small),
            flat(Buttons.L, "L", left, top + size * 0.05f + shoulder / 2, size * 0.86f, shoulder),
            flat(Buttons.R, "R", right, top + size * 0.05f + shoulder / 2, size * 0.86f, shoulder),
            flat(Buttons.SELECT, "SELECT", left, bottom - size * 0.08f - small / 2, size * 0.6f, small),
            flat(Buttons.START, "START", right, bottom - size * 0.08f - small / 2, size * 0.6f, small),
        )
    }

    // --- Drawing ---

    override fun onDraw(canvas: Canvas) {
        if (status == Native.PLAYING) {
            val even = shown.width() / 240 % 1 == 0f
            dots.isFilterBitmap = smooth || (!even && shown.width() / 240 < 3) // On small screens uneven dots would show
            if (!withTv) canvas.drawBitmap(picture, null, shown, dots)
            else {
                if (!shown.isEmpty) canvas.drawBitmap(picture, null, shown, dots)
                val width = Native.tvWidth()
                tvDots.isFilterBitmap = true
                if (width > 0) canvas.drawBitmap(tvPicture, Rect(0, 0, width, width * 3 / 4), tvShown, tvDots)
            }
            if (choicesUntil != 0L) choices().forEachIndexed { i, choice -> drawChoice(canvas, choicePlace(i), choice.first) }
        } else tellStatus(canvas)
        if (!showsButtons || opacity == 0) return
        val layer = if (opacity < 255) canvas.saveLayerAlpha(null, opacity) else 0
        drawButtons(canvas)
        if (layer != 0) canvas.restoreToCount(layer)
    }

    private fun drawChoice(canvas: Canvas, place: RectF, name: String) {
        fill.color = 0xE02E2E2E.toInt()
        canvas.drawRoundRect(place, place.height() / 3, place.height() / 3, fill)
        text.color = 0xFFFFFFFF.toInt()
        text.textSize = place.height() * 0.38f
        canvas.drawText(name, place.centerX(), place.centerY() + text.textSize * 0.36f, text)
    }

    private fun drawButtons(canvas: Canvas) {
        val color = COLORS.getOrElse(player) { 0xFF8A8A8A.toInt() }
        if (asStick) drawStick(canvas, color) else drawPad(canvas, cross, 0xFF2E2E2E.toInt())
        val third = cross.width() / 3
        fill.color = color
        if (!asStick) for ((key, x, y) in ARMS) if (touched and key != 0)
            canvas.drawCircle(cross.centerX() + x * third, cross.centerY() + y * third, third * 0.3f, fill)
        drawSwitch(canvas)
        for (b in buttons) {
            val held = touched and b.key != 0
            fill.color = if (held) color else 0xFF2E2E2E.toInt()
            val corner = if (b.round) b.place.width() / 2 else b.place.height() / 3
            canvas.drawRoundRect(b.place, corner, corner, fill)
            text.color = if (held) 0xFF000000.toInt() else 0xFFBBBBBB.toInt()
            text.textSize = if (b.name.length > 1) b.place.height() * 0.45f else b.place.height() * 0.5f
            canvas.drawText(b.name, b.place.centerX(), b.place.centerY() + text.textSize * 0.36f, text)
        }
    }

    private fun drawPad(canvas: Canvas, at: RectF, color: Int) {
        val third = at.width() / 3
        fill.color = color
        canvas.drawRoundRect(at.left, at.top + third, at.right, at.bottom - third, third / 4, third / 4, fill)
        canvas.drawRoundRect(at.left + third, at.top, at.right - third, at.bottom, third / 4, third / 4, fill)
    }
    private fun drawStick(canvas: Canvas, color: Int) {
        val most = cross.width() * 0.3f // The knob stays on its base, and points at the finger
        val far = if (stickFinger >= 0) hypot(stickX, stickY) else 0f
        val part = if (far > most) most / far else 1f
        val x = if (far > 0) stickX * part else 0f
        val y = if (far > 0) stickY * part else 0f
        fill.color = 0xFF2E2E2E.toInt()
        canvas.drawCircle(cross.centerX(), cross.centerY(), cross.width() / 2, fill)
        fill.color = if (far > 0 && touched and DIRECTIONS != 0) color else 0xFF6A6A6A.toInt()
        canvas.drawCircle(cross.centerX() + x, cross.centerY() + y, cross.width() * 0.22f, fill)
    }
    private fun drawSwitch(canvas: Canvas) { // Shows what one gets by touching it
        fill.color = 0xFF2E2E2E.toInt()
        canvas.drawRoundRect(switchPlace, switchPlace.height() / 3, switchPlace.height() / 3, fill)
        val inside = RectF(switchPlace).apply { inset((width() - height() * 0.6f) / 2, height() * 0.2f) }
        if (asStick) return drawPad(canvas, inside, 0xFFBBBBBB.toInt())
        fill.color = 0xFF6A6A6A.toInt()
        canvas.drawCircle(inside.centerX(), inside.centerY(), inside.width() / 2, fill)
        fill.color = 0xFFDDDDDD.toInt()
        canvas.drawCircle(inside.centerX(), inside.centerY(), inside.width() * 0.25f, fill)
    }

    private fun tellStatus(canvas: Canvas) {
        val unit = min(room.width(), room.height())
        val middle = addressPlace.top - unit * 0.12f
        val (first, second) = when (status) {
            Native.NO_PLACE -> R.string.no_place to 0
            Native.UNLIKE -> R.string.unlike to R.string.unlike_more
            Native.WAITING -> R.string.waiting to 0
            else -> R.string.searching to R.string.searching_more
        }
        text.color = 0xFFFFFFFF.toInt()
        text.textSize = unit * 0.055f
        canvas.drawText(resources.getString(first), room.centerX(), middle - unit * 0.06f, text)
        text.color = 0xFFAAAAAA.toInt()
        text.textSize = unit * 0.036f
        val more = if (status == Native.SEARCHING && address.isNotEmpty()) resources.getString(R.string.searching_at, address) else if (second != 0) resources.getString(second) else ""
        canvas.drawText(more, room.centerX(), middle + unit * 0.02f, text)
        if (status == Native.WAITING) return
        fill.color = 0xFF3A3A3A.toInt()
        canvas.drawRoundRect(addressPlace, addressPlace.height() / 3, addressPlace.height() / 3, fill)
        text.color = 0xFFFFFFFF.toInt()
        canvas.drawText(resources.getString(R.string.enter_address), addressPlace.centerX(), addressPlace.centerY() + text.textSize * 0.36f, text)
    }

    private companion object {
        val COLORS = intArrayOf(0xFF3FAE5A.toInt(), 0xFFD9483B.toInt(), 0xFF4C7FE0.toInt(), 0xFF9A5BC8.toInt()) // The players', as in the game
        const val FADES_AFTER = 60_000L // Milliseconds without a touch
        const val FADES_FOR = 1_500L
        const val DIRECTIONS = Buttons.RIGHT or Buttons.LEFT or Buttons.UP or Buttons.DOWN
        val ARMS = listOf(Triple(Buttons.RIGHT, 1, 0), Triple(Buttons.LEFT, -1, 0), Triple(Buttons.UP, 0, -1), Triple(Buttons.DOWN, 0, 1))
    }
}
