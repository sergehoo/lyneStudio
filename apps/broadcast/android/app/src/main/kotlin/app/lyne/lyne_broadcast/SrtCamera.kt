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
import io.github.thibaultbee.srtdroid.core.models.Stats
import io.github.thibaultbee.streampack.core.configuration.BitrateRegulatorConfig
import io.github.thibaultbee.streampack.ext.srt.configuration.mediadescriptor.SrtMediaDescriptor
import io.github.thibaultbee.streampack.ext.srt.regulator.DefaultSrtBitrateRegulator
import io.github.thibaultbee.streampack.ext.srt.regulator.controllers.DefaultSrtBitrateRegulatorController
import android.media.MediaCodecList
import android.util.Range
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
    private var regulated = false

    init {
        MethodChannel(messenger, "app.lyne.broadcast/srt").setMethodCallHandler(this)
        EventChannel(messenger, "app.lyne.broadcast/srt/events").setStreamHandler(this)
        registry.registerViewFactory("app.lyne.broadcast/srt-preview", object : PlatformViewFactory(StandardMessageCodec.INSTANCE) {
            override fun create(context: Context, viewId: Int, args: Any?): PlatformView {
                val view = PreviewView(context)
                previews += view
                streamer?.let { current -> bindPreview(view, current) }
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

    /** Une étape ou une erreur, envoyée à la régie (journal de Lyne Studio) : le diagnostic sans câble. */
    private fun log(message: String) = emit("log", mapOf("message" to message))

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
            "lastCrash" -> result.success(CrashLog.takeLast(activity))
            "stats" -> result.success(stats())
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
                log("erreur : ${error::class.java.simpleName} : ${error.message ?: ""}")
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
        val lens = call.argument<String>("lens") ?: context.defaultCameraId
        log("préparation : caméra $lens, ${call.argument<Int>("width")}×${call.argument<Int>("height")}, ${call.argument<Int>("fps")} i/s, ${call.argument<Int>("bitrateKbps")} kbit/s")
        val current = streamer ?: cameraSingleStreamer(context, lens).also {
            streamer = it
            watch(it)
            log("caméra ouverte")
        }
        val bitrate = call.argument<Int>("bitrateKbps")!! * 1000
        val resolution = Size(call.argument<Int>("width")!!, call.argument<Int>("height")!!)
        val fps = call.argument<Int>("fps")!!
        // Débit constant quand le codeur le sait (essai réel : en débit variable, le Samsung envoyait 9 Mbit/s pour 4,5
        // demandés) — le Wi-Fi tient alors plusieurs téléphones.
        val cbr = cbrSupported()
        val constant: MediaFormat.(Boolean) -> Unit = { _ ->
            if (cbr) setInteger(MediaFormat.KEY_BITRATE_MODE, MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR)
        }
        // H.264 High (meilleure image à débit égal) ; sinon Baseline, que tout codeur matériel accepte.
        val high = VideoConfig(mimeType = MediaFormat.MIMETYPE_VIDEO_AVC, startBitrate = bitrate, resolution = resolution, fps = fps,
                               gopDurationInS = 1f, profile = MediaCodecInfo.CodecProfileLevel.AVCProfileHigh, customize = constant)
        try {
            current.setConfig(AudioConfig(), high)
            log("codeur : H.264 High, débit ${if (cbr) "constant" else "variable (le codeur ne sait pas le débit constant)"}")
        } catch (error: Throwable) {
            log("H.264 High refusé (${error.message}) : Baseline")
            current.setConfig(AudioConfig(), VideoConfig(mimeType = MediaFormat.MIMETYPE_VIDEO_AVC, startBitrate = bitrate, resolution = resolution,
                                                         fps = fps, gopDurationInS = 1f, profile = MediaCodecInfo.CodecProfileLevel.AVCProfileBaseline,
                                                         customize = constant))
        }
        // Débit adaptatif : si le Wi-Fi sature, StreamPack baisse le débit du codeur (jusqu'à 40 % de la cible) plutôt que de
        // perdre des images ; il remonte quand le lien le permet.
        if (!regulated) {
            current.addBitrateRegulatorController(
                DefaultSrtBitrateRegulatorController.Factory(
                    DefaultSrtBitrateRegulator.Factory(),
                    BitrateRegulatorConfig(Range((bitrate * 0.4).toInt(), bitrate), Range(128_000, 128_000)),
                    500L
                )
            )
            regulated = true
            log("débit adaptatif : de ${(bitrate * 0.4).toInt() / 1000} à ${bitrate / 1000} kbit/s")
        }
        // L'aperçu se relie à part : il attend que sa surface existe, il ne doit jamais bloquer la diffusion (essai réel :
        // l'application restait figée sur l'écran de la caméra).
        for (view in previews.toList())
            bindPreview(view, current)
        log("prête à diffuser")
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
        log("envoi SRT vers ${call.argument<String>("host")}:${call.argument<Int>("port")}")
        current.open(descriptor)
        log("liaison SRT ouverte")
        current.startStream()
        log("diffusion en cours")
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

    private fun bindPreview(view: PreviewView, current: SingleStreamer) {
        scope.launch {
            try {
                view.setVideoSourceProvider(current)
                log("aperçu relié")
            } catch (error: Throwable) {
                log("aperçu impossible : ${error.message ?: error}")
            }
        }
    }

    private fun cbrSupported(): Boolean = MediaCodecList(MediaCodecList.REGULAR_CODECS).codecInfos.any { info ->
        info.isEncoder && info.supportedTypes.any { it.equals(MediaFormat.MIMETYPE_VIDEO_AVC, ignoreCase = true) } &&
            runCatching {
                info.getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC).encoderCapabilities
                    .isBitrateModeSupported(MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR)
            }.getOrDefault(false)
    }

    /** Mesures réelles du lien SRT, pour la télémétrie : débit envoyé, bande passante estimée, aller-retour, pertes. */
    private fun stats(): Map<String, Any?>? {
        val current = streamer ?: return null
        val metrics = runCatching { current.endpoint.metrics as? Stats }.getOrNull() ?: return null
        return mapOf(
            "sendMbps" to metrics.mbpsSendRate,
            "bandwidthMbps" to metrics.mbpsBandwidth,
            "rttMs" to metrics.msRTT,
            "sent" to metrics.pktSent,
            "lost" to metrics.pktSndLoss,
            "retransmitted" to metrics.pktRetrans,
            "dropped" to metrics.pktSndDrop,
            "encoderKbps" to ((current.videoEncoder?.bitrate ?: 0) / 1000)
        )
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

/** Un plantage de l'application est gardé dans un fichier, puis envoyé à la régie au lancement suivant. */
object CrashLog {
    private const val FILE = "derniere-erreur.txt"

    fun install(context: Context) {
        val previous = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, error ->
            runCatching {
                val trace = error.stackTrace.take(8).joinToString(" < ") { "${it.className.substringAfterLast('.')}.${it.methodName}:${it.lineNumber}" }
                java.io.File(context.filesDir, FILE).writeText("${error::class.java.simpleName} : ${error.message ?: ""} @ $trace".take(900))
            }
            previous?.uncaughtException(thread, error)
        }
    }

    fun takeLast(context: Context): String? {
        val file = java.io.File(context.filesDir, FILE)
        if (!file.exists())
            return null
        val text = runCatching { file.readText() }.getOrNull()
        file.delete()
        return text
    }
}
