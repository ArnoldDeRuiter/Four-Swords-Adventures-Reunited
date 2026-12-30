package reunited.companion

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Bundle
import android.text.InputType
import android.text.method.DigitsKeyListener
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.Toast
import kotlin.random.Random

class MainActivity : Activity() {
    private lateinit var view: GameView
    private var wifi: WifiManager.WifiLock? = null
    private val kept by lazy { getPreferences(Context.MODE_PRIVATE) }

    // It gets its place back by this number
    private val device: Int by lazy {
        if (!kept.contains("device")) kept.edit().putInt("device", Random.nextInt()).apply()
        kept.getInt("device", 0)
    }

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        view = GameView(this, ::askAddress)
        setContentView(view)
        // Without this Wi-Fi sleeps between packets, and pictures come in bursts
        val mode = if (Build.VERSION.SDK_INT >= 29) WifiManager.WIFI_MODE_FULL_LOW_LATENCY else @Suppress("DEPRECATION") WifiManager.WIFI_MODE_FULL_HIGH_PERF
        wifi = (applicationContext.getSystemService(Context.WIFI_SERVICE) as? WifiManager)?.createWifiLock(mode, "companion:game")
        takeAddress(intent)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        takeAddress(intent)
    }
    private fun takeAddress(intent: Intent) { // adb shell am start -n reunited.companion/.MainActivity -e address 10.0.2.2
        intent.getStringExtra("address")?.let { kept.edit().putString("address", it).apply() }
    }

    override fun onResume() {
        super.onResume()
        wifi?.acquire()
        connect()
        view.resume()
        hideBars()
    }
    override fun onPause() {
        view.pause()
        Native.stop()
        wifi?.release()
        super.onPause()
    }
    private fun connect() {
        view.address = kept.getString("address", "") ?: ""
        if (Native.start(device, view.address)) return
        Toast.makeText(this, R.string.address_wrong, Toast.LENGTH_LONG).show()
        view.address = ""
        Native.start(device, "")
    }

    private fun askAddress() {
        val field = EditText(this).apply {
            keyListener = DigitsKeyListener.getInstance("0123456789.,") // Some number keyboards only have a comma
            setRawInputType(InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL)
            setHint(R.string.address_example)
            setText(kept.getString("address", ""))
            setSelection(text.length)
        }
        val side = (20 * resources.displayMetrics.density).toInt()
        val around = FrameLayout(this).apply { setPadding(side, 0, side, 0); addView(field) }
        val dialog = AlertDialog.Builder(this).setTitle(R.string.enter_address).setMessage(R.string.address_about).setView(around)
            .setPositiveButton(R.string.ok) { _, _ ->
                kept.edit().putString("address", field.text.toString().trim().replace(',', '.')).apply()
                connect()
            }
            .setNegativeButton(R.string.cancel, null).create()
        dialog.window?.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE)
        dialog.show()
        field.requestFocus()
    }

    // --- Controllers and keyboards ---

    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        val key = Buttons.ofKey(e.keyCode)
        if (key == 0) return super.dispatchKeyEvent(e)
        if (e.repeatCount == 0) view.controllerKey(key, e.action == KeyEvent.ACTION_DOWN)
        return true
    }
    override fun dispatchGenericMotionEvent(e: MotionEvent): Boolean {
        if (!Buttons.isStick(e)) return super.dispatchGenericMotionEvent(e)
        view.controllerSticks(Buttons.ofSticks(e))
        return true
    }

    override fun onWindowFocusChanged(has: Boolean) {
        super.onWindowFocusChanged(has)
        if (has) hideBars()
    }
    private fun hideBars() {
        if (Build.VERSION.SDK_INT >= 30) window.insetsController?.run {
            systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            hide(WindowInsets.Type.systemBars())
        }
        else @Suppress("DEPRECATION") window.decorView.run {
            systemUiVisibility = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
        }
    }
}
