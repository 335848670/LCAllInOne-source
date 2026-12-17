#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// Targeted Guest layout recovery for the explicitly selected per-App
// UIKit mode. The host never modifies a remote Guest hierarchy.
@interface LCOrbitGuestUIKitDiagnostics : NSObject
// Host-only mirror for the sandboxed LiveProcess, containing no personal data.
+ (void)synchronizeUIKitModesToGuests;
+ (void)startInLiveProcess;
// Host-only: signal a particular running Guest after its view is reactivated.
+ (void)notifyGuestActivatedBundle:(NSString *)bundle container:(NSString *)container;
@end

NS_ASSUME_NONNULL_END
