package app.lyne.lyne_broadcast

import android.os.Build
import android.os.PowerManager
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

class MainActivity : FlutterActivity() {
    private var srt: SrtCamera? = null

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        CrashLog.install(applicationContext)
        // Diffusion SRT native (caméra, codeur matériel, envoi chiffré vers la régie) : voir SrtCamera.
        srt = SrtCamera(this, flutterEngine.dartExecutor.binaryMessenger, flutterEngine.platformViewsController.registry)
        // État thermique du système, lu par l'écran de diffusion (Android 10 et plus ; sinon « inconnu »).
        MethodChannel(flutterEngine.dartExecutor.binaryMessenger, "app.lyne.broadcast/thermal").setMethodCallHandler { call, result ->
            if (call.method != "state") {
                result.notImplemented()
                return@setMethodCallHandler
            }
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
                result.success("inconnu")
                return@setMethodCallHandler
            }
            val power = getSystemService(POWER_SERVICE) as PowerManager
            result.success(
                when (power.currentThermalStatus) {
                    PowerManager.THERMAL_STATUS_NONE, PowerManager.THERMAL_STATUS_LIGHT -> "nominal"
                    PowerManager.THERMAL_STATUS_MODERATE -> "fair"
                    PowerManager.THERMAL_STATUS_SEVERE -> "serious"
                    else -> "critical"
                }
            )
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        srt?.onPermissionResult(requestCode)
    }

    override fun onDestroy() {
        srt?.dispose()
        srt = null
        super.onDestroy()
    }
}
