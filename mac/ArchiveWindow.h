// A small browser for BBC Micro and Electron software archives. The person browses the site; when they click
// a link to a disc or tape image, Sapling fetches that one file and runs it.
#pragma once
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

@protocol ArchiveClient
- (void)received:(NSData *)data named:(NSString *)name from:(NSURL *)address;
@end

@interface ArchiveWindow : NSWindowController <WKNavigationDelegate, WKUIDelegate>
- (instancetype)initWithClient:(id<ArchiveClient>)client;
- (void)open:(int)site;         // an index into archiveSites
@end

struct ArchiveSite { const char *title, *home, *host; };
extern const ArchiveSite archiveSites[2];
