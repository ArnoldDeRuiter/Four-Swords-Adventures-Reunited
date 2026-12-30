package reunited.companion

import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import kotlin.math.abs

/** The GBA's buttons as bits, and the right stick for formations, as handheld/link.h has them. */
object Buttons {
    const val A = 1
    const val B = 2
    const val SELECT = 4
    const val START = 8
    const val RIGHT = 16
    const val LEFT = 32
    const val UP = 64
    const val DOWN = 128
    const val R = 256
    const val L = 512
    const val FORMATION = 1 shl 16 // Only in this app, shown as C: with it, the directions are the right stick's, which was the GameCube's C-stick
    private const val STICK_RIGHT = 1 shl 24
    private const val STICK_LEFT = 1 shl 25
    private const val STICK_UP = 1 shl 26
    private const val STICK_DOWN = 1 shl 27

    /** The same buttons as on the Wii U: X is Select too, and Y is L. */
    fun ofKey(code: Int): Int = when (code) {
        KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_X -> A
        KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_Z -> B
        KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_DEL -> SELECT
        KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_ENTER -> START
        KeyEvent.KEYCODE_DPAD_RIGHT -> RIGHT
        KeyEvent.KEYCODE_DPAD_LEFT -> LEFT
        KeyEvent.KEYCODE_DPAD_UP -> UP
        KeyEvent.KEYCODE_DPAD_DOWN -> DOWN
        KeyEvent.KEYCODE_BUTTON_R1, KeyEvent.KEYCODE_BUTTON_R2, KeyEvent.KEYCODE_S -> R
        KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_A -> L
        else -> 0
    }

    fun ofSticks(e: MotionEvent): Int {
        val move = toward(e, MotionEvent.AXIS_X, MotionEvent.AXIS_Y, 0.4f) or toward(e, MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y, 0.4f)
        val x = e.getAxisValue(MotionEvent.AXIS_Z)
        val y = e.getAxisValue(MotionEvent.AXIS_RZ)
        val formation = when {
            maxOf(abs(x), abs(y)) < 0.6f -> 0
            abs(x) > abs(y) -> if (x > 0) STICK_RIGHT else STICK_LEFT
            else -> if (y > 0) STICK_DOWN else STICK_UP
        }
        return move or formation
    }

    /** What the console hears of these. */
    fun sent(keys: Int): Int {
        if (keys and FORMATION == 0) return keys
        val stick = (if (keys and RIGHT != 0) STICK_RIGHT else 0) or (if (keys and LEFT != 0) STICK_LEFT else 0) or
            (if (keys and UP != 0) STICK_UP else 0) or (if (keys and DOWN != 0) STICK_DOWN else 0)
        return keys and (FORMATION or RIGHT or LEFT or UP or DOWN).inv() or stick
    }

    fun toward(x: Float, y: Float, least: Float): Int =
        (if (x > least) RIGHT else if (x < -least) LEFT else 0) or (if (y > least) DOWN else if (y < -least) UP else 0)

    fun isStick(e: MotionEvent) = e.isFromSource(InputDevice.SOURCE_JOYSTICK) && e.action == MotionEvent.ACTION_MOVE

    private fun toward(e: MotionEvent, across: Int, down: Int, least: Float) = toward(e.getAxisValue(across), e.getAxisValue(down), least)
}
