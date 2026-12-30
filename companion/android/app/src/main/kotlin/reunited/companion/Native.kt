package reunited.companion

import android.graphics.Bitmap

/** What cpp/companion.cpp has. Only for the main thread. */
object Native {
    init { System.loadLibrary("companion") }

    // As CompanionPlayer::Status
    const val SEARCHING = 0
    const val NO_PLACE = 1
    const val UNLIKE = 2
    const val WAITING = 3
    const val PLAYING = 4

    external fun start(device: Int, address: String): Boolean
    external fun stop()
    external fun hold(buttons: Int)
    external fun status(): Int
    external fun player(): Int
    external fun shakes(): Boolean
    external fun inUse(): Boolean
    external fun watch(on: Boolean, fast: Boolean)
    external fun tvPicture(to: Bitmap, seen: Int): Int
    external fun tvWidth(): Int
    external fun picture(to: Bitmap, seen: Int): Int
}
