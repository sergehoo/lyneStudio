import Flutter
import UIKit

@main
@objc class AppDelegate: FlutterAppDelegate, FlutterImplicitEngineDelegate {
  override func application(
    _ application: UIApplication,
    didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?
  ) -> Bool {
    return super.application(application, didFinishLaunchingWithOptions: launchOptions)
  }

  func didInitializeImplicitFlutterEngine(_ engineBridge: FlutterImplicitEngineBridge) {
    GeneratedPluginRegistrant.register(with: engineBridge.pluginRegistry)
    // État thermique du système, lu par l'écran de diffusion (pas de température en degrés : iOS ne la donne pas).
    if let registrar = engineBridge.pluginRegistry.registrar(forPlugin: "LyneThermal") {
      let channel = FlutterMethodChannel(name: "app.lyne.broadcast/thermal", binaryMessenger: registrar.messenger())
      channel.setMethodCallHandler { call, result in
        guard call.method == "state" else { return result(FlutterMethodNotImplemented) }
        switch ProcessInfo.processInfo.thermalState {
        case .nominal: result("nominal")
        case .fair: result("fair")
        case .serious: result("serious")
        case .critical: result("critical")
        @unknown default: result("inconnu")
        }
      }
    }
  }
}
