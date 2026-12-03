// Native profile capability probe. No permission prompts or sandbox workarounds.
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
int main() {
 @autoreleasepool {
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  NSArray<NSScreen*>* screens = [NSScreen screens];
  NSString* shm = [NSString stringWithFormat:@"/fv-acceptance-probe-%d", getpid()];
  int fd = shm_open(shm.UTF8String, O_CREAT|O_EXCL|O_RDWR, 0600);
  int shmError = fd < 0 ? errno : 0;
  if (fd >= 0) { close(fd); shm_unlink(shm.UTF8String); }
  NSMutableArray* scales = [NSMutableArray array];
  for (NSScreen* screen in screens) [scales addObject:@(screen.backingScaleFactor)];
  NSDictionary* report = @{@"schema":@"finalverse.native-capability/1", @"metal_device":device ? device.name : @"",
   @"display_count":@(screens.count), @"backing_scales":scales, @"shared_memory":@(fd >= 0), @"shared_memory_errno":@(shmError),
   @"native_profile_available":@(device && screens.count && fd >= 0), @"note":@"Capability only; input, rendered text and visual acceptance still require the native journey."};
  NSData* data = [NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:nil];
  fwrite(data.bytes,1,data.length,stdout); puts("");
  return device && screens.count && fd >= 0 ? 0 : 2;
 }
}
