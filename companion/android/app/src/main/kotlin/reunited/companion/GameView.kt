package reunited.companion

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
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
    private var whole = false // Every dot equally large, instead of as large as it fits

    private var touched = 0
    private var controller = 0 // Its buttons
    private var sticks = 0
    private var showsButtons = true

    private class Button(val key: Int, val name: String, val place: RectF, val round: Boolean) {
        fun near(x: Float, y: Float): Boolean {
            val more = min(place.width(), place.height()) * 0.25f // Thumbs are large
            return if (round) hypot(x - place.centerX(), y - place.centerY()) < place.width() / 2 + more
            else x > place.left - more && x < place.right + more && y > place.top - more && y < place.bottom + more
        }
    }

    private var buttons = emptyList<Button>()
    private val cross = RectF()
    private val shown = RectF()
    private val addressPlace = RectF()
    private var room = RectF()

    private val dots = Paint()
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD }

    init { isHapticFeedbackEnabled = true }

    fun resume() = Choreographer.getInstance().postFrameCallback(this)
    fun pause() {
        Choreographer.getInstance().removeFrameCallback(this)
        touched = 0; controller = 0; sticks = 0
        tell()
    }

    override fun doFrame(time: Long) {
        Choreographer.getInstance().postFrameCallback(this)
        val number = Native.picture(picture, seen)
        val statusNow = Native.status()
        val playerNow = Native.player()
        if (number == seen && statusNow == status && playerNow == player) return
        seen = number; status = statusNow; player = playerNow
        invalidate()
    }

    // --- Buttons ---

    private fun tell() = Native.hold(touched or controller or sticks)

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
        arrange()
    }

    override fun performClick() = super.performClick()
    override fun onTouchEvent(e: MotionEvent): Boolean {
        val begins = e.actionMasked == MotionEvent.ACTION_DOWN || e.actionMasked == MotionEvent.ACTION_POINTER_DOWN
        val x = e.getX(e.actionIndex)
        val y = e.getY(e.actionIndex)
        if (begins && status != Native.PLAYING && addressPlace.contains(x, y)) { performClick(); askAddress(); return true }
        if (begins && !showsButtons) {
            showsButtons = true
            arrange()
            return true
        }
        val lifted = when (e.actionMasked) { MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> e.actionIndex; else -> -1 }
        var now = 0
        if (e.actionMasked != MotionEvent.ACTION_CANCEL)
            for (i in 0 until e.pointerCount) if (i != lifted) now = now or keysAt(e.getX(i), e.getY(i))
        if (begins && keysAt(x, y) == 0 && status == Native.PLAYING && shown.contains(x, y)) {
            performClick()
            whole = !whole
            arrange()
        }
        if (now and touched.inv() != 0) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY)
        if (now != touched) { touched = now; tell(); invalidate() }
        return true
    }
    private fun keysAt(x: Float, y: Float): Int {
        val across = x - cross.centerX()
        val down = y - cross.centerY()
        val far = hypot(across, down)
        if (far < cross.width() * 0.7f) return if (far < cross.width() * 0.08f) 0 else Buttons.toward(across / far, down / far, 0.38f) // Eight ways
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
    private fun arrangeButtons(size: Float, left: Float, right: Float, top: Float, bottom: Float) {
        if (!showsButtons) {
            buttons = emptyList()
            cross.setEmpty()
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
        buttons = listOf(
            round(Buttons.A, "A", right + size * 0.24f, middle - size * 0.12f),
            round(Buttons.B, "B", right - size * 0.24f, middle + size * 0.12f),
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
            dots.isFilterBitmap = !even && shown.width() / 240 < 3 // On small screens uneven dots would show
            canvas.drawBitmap(picture, null, shown, dots)
        } else tellStatus(canvas)
        if (showsButtons) drawButtons(canvas)
    }

    private fun drawButtons(canvas: Canvas) {
        val color = COLORS.getOrElse(player) { 0xFF8A8A8A.toInt() }
        val third = cross.width() / 3
        fill.color = 0xFF2E2E2E.toInt()
        canvas.drawRoundRect(cross.left, cross.top + third, cross.right, cross.bottom - third, third / 4, third / 4, fill)
        canvas.drawRoundRect(cross.left + third, cross.top, cross.right - third, cross.bottom, third / 4, third / 4, fill)
        fill.color = color
        for ((key, x, y) in ARMS) if (touched and key != 0)
            canvas.drawCircle(cross.centerX() + x * third, cross.centerY() + y * third, third * 0.3f, fill)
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

    private fun tellStatus(canvas: Canvas) {
        val unit = min(room.width(), room.height())
        val (first, second) = when (status) {
            Native.NO_PLACE -> R.string.no_place to 0
            Native.UNLIKE -> R.string.unlike to R.string.unlike_more
            Native.WAITING -> R.string.waiting to 0
            else -> R.string.searching to R.string.searching_more
        }
        text.color = 0xFFFFFFFF.toInt()
        text.textSize = unit * 0.055f
        canvas.drawText(resources.getString(first), shown.centerX(), shown.centerY() - unit * 0.06f, text)
        text.color = 0xFFAAAAAA.toInt()
        text.textSize = unit * 0.036f
        val more = if (status == Native.SEARCHING && address.isNotEmpty()) resources.getString(R.string.searching_at, address) else if (second != 0) resources.getString(second) else ""
        canvas.drawText(more, shown.centerX(), shown.centerY() + unit * 0.02f, text)
        if (status == Native.WAITING) return
        fill.color = 0xFF3A3A3A.toInt()
        canvas.drawRoundRect(addressPlace, addressPlace.height() / 3, addressPlace.height() / 3, fill)
        text.color = 0xFFFFFFFF.toInt()
        canvas.drawText(resources.getString(R.string.enter_address), addressPlace.centerX(), addressPlace.centerY() + text.textSize * 0.36f, text)
    }

    private companion object {
        val COLORS = intArrayOf(0xFF3FAE5A.toInt(), 0xFFD9483B.toInt(), 0xFF4C7FE0.toInt(), 0xFF9A5BC8.toInt()) // The players', as in the game
        val ARMS = listOf(Triple(Buttons.RIGHT, 1, 0), Triple(Buttons.LEFT, -1, 0), Triple(Buttons.UP, 0, -1), Triple(Buttons.DOWN, 0, 1))
    }
}
