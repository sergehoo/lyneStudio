package app.lyne.lyne_broadcast

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.PointF
import android.graphics.Rect
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.util.Size
import android.view.View
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.EventChannel
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel
import io.flutter.plugin.common.StandardMessageCodec
import io.flutter.plugin.platform.PlatformView
import io.flutter.plugin.platform.PlatformViewFactory
import io.flutter.plugin.platform.PlatformViewRegistry
import io.github.thibaultbee.streampack.core.elements.sources.video.camera.ICameraSource
import io.github.thibaultbee.streampack.core.elements.sources.video.camera.extensions.cameraManager
import io.github.thibaultbee.streampack.core.elements.sources.video.camera.extensions.defaultCameraId
import io.github.thibaultbee.streampack.core.elements.sources.video.camera.extensions.isFrontCamera
import io.github.thibaultbee.streampack.core.interfaces.setCameraId
import io.github.thibaultbee.streampack.core.streamers.single.AudioConfig
import io.github.thibaultbee.streampack.core.streamers.single.SingleStreamer
import io.github.thibaultbee.streampack.core.streamers.single.VideoConfig
import io.github.thibaultbee.streampack.core.streamers.single.cameraSingleStreamer
import io.github.thibaultbee.streampack.ext.srt.configuration.mediadescriptor.SrtMediaDescriptor
import io.github.thibaultbee.streampack.ui.views.PreviewView
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch

/**
 * Lyne Broadcast en SRT (Android) : caméra et codeur H.264 matériels de StreamPack (Apache-2.0), envoi SRT chiffré
 * directement vers la régie, à débit fixe — le chemin de Larix, qui garde la qualité sur un Wi-Fi local.
 *
 * Canal « app.lyne.broadcast/srt » (ordres), « app.lyne.broadcast/srt/events » (état, erreurs), vue
 * « app.lyne.broadcast/srt-preview » (aperçu de la caméra).
 */
class SrtCamera(private val activity: Activity, messenger: BinaryMessenger, registry: PlatformViewRegistry) :
    MethodChannel.MethodCallHandler, EventChannel.StreamHandler {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private var streamer: SingleStreamer? = null
    private var events: EventChannel.EventSink? = null
    private var pendingPermission: MethodChannel.Result? = null
    private val previews = mutableListOf<PreviewView>()

    init {
        MethodChannel(messenger, "app.lyne.broadcast/srt").setMethodCallHandler(this)
        EventChannel(messenger, "app.lyne.broadcast/srt/events").setStreamHandler(this)
        registry.registerViewFactory("app.lyne.broadcast/srt-preview", object : PlatformViewFactory(StandardMessageCodec.INSTANCE) {
            override fun create(context: Context, viewId: Int, args: Any?): PlatformView {
                val view = PreviewView(context)
                previews += view
                streamer?.let { current -> scope.launch { runCatching { view.setVideoSourceProvider(current) } } }
                return object : PlatformView {
                    override fun getView(): View = view
                    override fun dispose() {
                        previews -= view
                    }
                }
            }
        })
    }

    override fun onListen(arguments: Any?, sink: EventChannel.EventSink?) {
        events = sink
    }

    override fun onCancel(arguments: Any?) {
        events = null
    }

    private fun emit(type: String, values: Map<String, Any?> = emptyMap()) {
        events?.success(mapOf("type" to type) + values)
    }

    override fun onMethodCall(call: MethodCall, result: MethodChannel.Result) {
        when (call.method) {
            "permissions" -> requestPermissions(result)
            "prepare" -> run(result) { prepare(call) }
            "start" -> run(result) { start(call) }
            "stop" -> run(result) { stop() }
            "release" -> run(result) { release() }
            "lenses" -> result.success(lenses())
            "selectLens" -> run(result) { streamer?.setCameraId(call.argument<String>("id")!!) }
            "zoom" -> run(result) {
                camera()?.settings?.zoom?.let { zoom ->
                    val range = zoom.availableRatioRange
                    zoom.setZoomRatio(call.argument<Double>("level")!!.toFloat().coerceIn(range.lower, range.upper))
                }
            }
            "focus" -> run(result) { focusAt(call.argument<Double>("x")!!, call.argument<Double>("y")!!) }
            "hasTorch" -> result.success(camera()?.settings?.flash?.isAvailable == true)
            "torch" -> run(result) { camera()?.settings?.flash?.setIsEnable(call.argument<Boolean>("on") == true) }
            "mute" -> {
                streamer?.audioInput?.isMuted = call.argument<Boolean>("on") == true
                result.success(null)
            }
            else -> result.notImplemented()
        }
    }

    /** Un ordre qui attend la caméra ou le réseau : sur le fil principal, l'erreur rendue en clair à Flutter. */
    private fun run(result: MethodChannel.Result, block: suspend () -> Any?) {
        scope.launch {
            try {
                val value = block()
                result.success(if (value is Unit) null else value)
            } catch (error: Throwable) {
                result.error("srt", error.message ?: error.toString(), null)
            }
        }
    }

    // --- Autorisations : caméra et micro, demandées au système ------------------------------------------------------

    private fun granted(permission: String) =
        ContextCompat.checkSelfPermission(activity, permission) == PackageManager.PERMISSION_GRANTED

    private fun requestPermissions(result: MethodChannel.Result) {
        if (granted(Manifest.permission.CAMERA) && granted(Manifest.permission.RECORD_AUDIO)) {
            result.success(true)
            return
        }
        pendingPermission?.success(false)
        pendingPermission = result
        ActivityCompat.requestPermissions(activity, arrayOf(Manifest.permission.CAMERA, Manifest.permission.RECORD_AUDIO), PERMISSION_REQUEST)
    }

    fun onPermissionResult(requestCode: Int): Boolean {
        if (requestCode != PERMISSION_REQUEST)
            return false
        pendingPermission?.success(granted(Manifest.permission.CAMERA) && granted(Manifest.permission.RECORD_AUDIO))
        pendingPermission = null
        return true
    }

    // --- Caméra, codeur, envoi ---------------------------------------------------------------------------------------

    @Suppress("MissingPermission")   // vérifiée juste avant
    private suspend fun prepare(call: MethodCall) {
        if (!granted(Manifest.permission.CAMERA) || !granted(Manifest.permission.RECORD_AUDIO))
            throw IllegalStateException("Autorisez la caméra et le micro pour Lyne Broadcast (Réglages du téléphone).")
        val context = activity.applicationContext
        val current = streamer ?: cameraSingleStreamer(context, call.argument<String>("lens") ?: context.defaultCameraId).also {
            streamer = it
            watch(it)
        }
        val bitrate = call.argument<Int>("bitrateKbps")!! * 1000
        val resolution = Size(call.argument<Int>("width")!!, call.argument<Int>("height")!!)
        val fps = call.argument<Int>("fps")!!
        // H.264 High (meilleure image à débit égal) ; sinon Baseline, que tout codeur matériel accepte.
        val high = VideoConfig(mimeType = MediaFormat.MIMETYPE_VIDEO_AVC, startBitrate = bitrate, resolution = resolution, fps = fps,
                               gopDurationInS = 1f, profile = MediaCodecInfo.CodecProfileLevel.AVCProfileHigh)
        try {
            current.setConfig(AudioConfig(), high)
        } catch (error: Throwable) {
            current.setConfig(AudioConfig(), VideoConfig(mimeType = MediaFormat.MIMETYPE_VIDEO_AVC, startBitrate = bitrate, resolution = resolution,
                                                         fps = fps, gopDurationInS = 1f, profile = MediaCodecInfo.CodecProfileLevel.AVCProfileBaseline))
        }
        for (view in previews.toList())
            runCatching { view.setVideoSourceProvider(current) }
    }

    private suspend fun start(call: MethodCall) {
        val current = streamer ?: throw IllegalStateException("Caméra pas prête.")
        val descriptor = SrtMediaDescriptor(
            host = call.argument<String>("host")!!,
            port = call.argument<Int>("port")!!,
            passPhrase = call.argument<String>("passphrase"),
            latency = call.argument<Int>("latencyMs"),
            connectionTimeout = 5000
        )
        current.open(descriptor)
        current.startStream()
    }

    private suspend fun stop() {
        val current = streamer ?: return
        runCatching { current.stopStream() }
        runCatching { current.close() }
    }

    private suspend fun release() {
        stop()
        streamer?.release()
        streamer = null
    }

    fun dispose() {
        val current = streamer
        streamer = null
        scope.launch {
            runCatching { current?.release() }
            scope.cancel()
        }
    }

    private fun watch(current: SingleStreamer) {
        scope.launch {
            current.isStreamingFlow.collect { streaming -> emit("streaming", mapOf("on" to streaming)) }
        }
        scope.launch {
            current.throwableFlow.collect { error ->
                if (error != null)
                    emit("error", mapOf("message" to (error.message ?: error.toString())))
            }
        }
    }

    private fun camera(): ICameraSource? = streamer?.videoInput?.sourceFlow?.value as? ICameraSource

    private fun lenses(): List<Map<String, String>> {
        val manager = activity.cameraManager
        var back = 0
        return manager.cameraIdList.map { id ->
            val label = if (manager.isFrontCamera(id)) "Caméra avant" else "Caméra arrière ${++back}"
            mapOf("id" to id, "label" to label)
        }
    }

    private suspend fun focusAt(x: Double, y: Double) {
        val view = previews.firstOrNull() ?: return
        val settings = camera()?.settings ?: return
        val width = view.width.coerceAtLeast(1)
        val height = view.height.coerceAtLeast(1)
        settings.focusMetering.onTap(activity, PointF((x * width).toFloat(), (y * height).toFloat()), Rect(0, 0, width, height), 0)
    }

    private companion object {
        const val PERMISSION_REQUEST = 4242
    }
}
