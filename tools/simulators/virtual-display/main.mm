// lyne-virtual-display — écran virtuel macOS pour essayer le branchement, le
// débranchement et la reconnexion d'un écran de sortie sans matériel.
//
//   lyne-virtual-display --name "Lyne Sim LED" --width 1920 --height 1080 --hz 60
//
// L'écran existe tant que le processus tourne ; l'arrêter (Ctrl+C, SIGTERM)
// équivaut à débrancher le câble.
//
// ATTENTION : outil de développement uniquement. Il s'appuie sur
// CGVirtualDisplay, une interface non documentée de CoreGraphics qui peut
// changer ou disparaître d'une version de macOS à l'autre. Il n'est jamais
// livré avec le produit et un essai réussi avec lui ne vaut pas validation
// sur un écran, un processeur LED ou un câble réels.

#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(NSUInteger)width height:(NSUInteger)height refreshRate:(double)refreshRate;
@end

@interface CGVirtualDisplaySettings : NSObject
@property (nonatomic) unsigned int hiDPI;
@property (nonatomic, retain) NSArray *modes;
@end

@interface CGVirtualDisplayDescriptor : NSObject
@property (nonatomic, retain) dispatch_queue_t queue;
@property (nonatomic, retain) NSString *name;
@property (nonatomic) unsigned int maxPixelsWide;
@property (nonatomic) unsigned int maxPixelsHigh;
@property (nonatomic) CGSize sizeInMillimeters;
@property (nonatomic) unsigned int productID;
@property (nonatomic) unsigned int vendorID;
@property (nonatomic) unsigned int serialNum;
@property (nonatomic, copy) void (^terminationHandler)(id, id);
@end

@interface CGVirtualDisplay : NSObject
- (instancetype)initWithDescriptor:(CGVirtualDisplayDescriptor *)descriptor;
- (BOOL)applySettings:(CGVirtualDisplaySettings *)settings;
@property (nonatomic, readonly) CGDirectDisplayID displayID;
@end

static const char *argValue(int argc, const char *argv[], const char *name, const char *fallback)
{
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0)
            return argv[i + 1];
    }
    return fallback;
}

int main(int argc, const char *argv[])
{
    @autoreleasepool {
        NSString *name = [NSString stringWithUTF8String:argValue(argc, argv, "--name", "Lyne Sim Display")];
        const unsigned int width = (unsigned int)std::atoi(argValue(argc, argv, "--width", "1920"));
        const unsigned int height = (unsigned int)std::atoi(argValue(argc, argv, "--height", "1080"));
        const double hz = std::atof(argValue(argc, argv, "--hz", "60"));
        const unsigned int serial = (unsigned int)std::atoi(argValue(argc, argv, "--serial", "1"));

        if (width < 320 || height < 240 || hz <= 0.0) {
            std::fprintf(stderr, "Paramètres invalides (largeur, hauteur ou fréquence).\n");
            return 2;
        }

        // Les classes sont résolues à l'exécution : si macOS ne les fournit
        // plus, on le dit clairement au lieu d'échouer à l'édition de liens.
        Class descriptorClass = NSClassFromString(@"CGVirtualDisplayDescriptor");
        Class displayClass = NSClassFromString(@"CGVirtualDisplay");
        Class settingsClass = NSClassFromString(@"CGVirtualDisplaySettings");
        Class modeClass = NSClassFromString(@"CGVirtualDisplayMode");
        if (!descriptorClass || !displayClass || !settingsClass || !modeClass) {
            std::fprintf(stderr, "CGVirtualDisplay indisponible sur cette version de macOS : simulateur d'écran inutilisable.\n");
            return 3;
        }

        CGVirtualDisplayDescriptor *descriptor = [[descriptorClass alloc] init];
        descriptor.queue = dispatch_get_main_queue();
        descriptor.name = name;
        descriptor.maxPixelsWide = width;
        descriptor.maxPixelsHigh = height;
        // Dimensions physiques plausibles (≈ 100 ppp) pour un écran de ce format.
        descriptor.sizeInMillimeters = CGSizeMake(width * 25.4 / 100.0, height * 25.4 / 100.0);
        descriptor.vendorID = 0x4C59;   // « LY » — identifiant de simulation, non attribué
        descriptor.productID = 0x5349;  // « SI »
        descriptor.serialNum = serial;

        CGVirtualDisplay *display = [[displayClass alloc] initWithDescriptor:descriptor];
        if (!display) {
            std::fprintf(stderr, "Création de l'écran virtuel refusée par le système.\n");
            return 4;
        }

        CGVirtualDisplaySettings *settings = [[settingsClass alloc] init];
        settings.hiDPI = 0;
        settings.modes = @[ [[modeClass alloc] initWithWidth:width height:height refreshRate:hz] ];
        if (![display applySettings:settings]) {
            std::fprintf(stderr, "Mode %ux%u @ %.2f Hz refusé par le système.\n", width, height, hz);
            return 5;
        }

        std::printf("écran virtuel prêt : \"%s\" %ux%u @ %.2f Hz (identifiant %u)\n",
                    name.UTF8String, width, height, hz, display.displayID);
        std::fflush(stdout);

        // SIGINT / SIGTERM : sortie propre, l'écran disparaît avec le processus.
        signal(SIGINT, SIG_IGN);
        signal(SIGTERM, SIG_IGN);
        for (NSNumber *number in @[ @(SIGINT), @(SIGTERM) ]) {
            dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, number.unsignedIntValue, 0,
                                                              dispatch_get_main_queue());
            dispatch_source_set_event_handler(source, ^{
                std::printf("écran virtuel retiré\n");
                std::fflush(stdout);
                std::exit(0);
            });
            dispatch_resume(source);
            // La source doit vivre aussi longtemps que le processus.
            CFBridgingRetain(source);
        }

        [[NSRunLoop mainRunLoop] run];
        (void)display;
    }
    return 0;
}
