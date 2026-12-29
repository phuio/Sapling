#import "ArchiveWindow.h"
#include "../core/files.h"

const ArchiveSite archiveSites[2] = {
    {"BBC Micro Games Archive", "https://www.bbcmicro.co.uk/", "bbcmicro.co.uk"},
    {"Stairway to Hell", "https://www.stairwaytohell.com/bbc/index.html", "stairwaytohell.com"},
};
static NSString *str(const char *s) { return [NSString stringWithUTF8String:s]; }

@interface ArchiveWindow ()
@property(nonatomic, weak) id<ArchiveClient> client;
@property(nonatomic, strong) WKWebView *web;
@property(nonatomic, strong) NSTextField *status;
@property(nonatomic, strong) NSURLSessionDataTask *task;
@property(nonatomic) int site;
@end

@implementation ArchiveWindow

- (instancetype)initWithClient:(id<ArchiveClient>)client {
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1000, 720)
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                        NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    if (!(self = [super initWithWindow:w])) return nil;
    self.client = client;
    w.releasedWhenClosed = NO;
    w.tabbingMode = NSWindowTabbingModeDisallowed;
    w.minSize = NSMakeSize(480, 320);

    const CGFloat bar = 40;
    NSView *root = w.contentView;
    NSRect b = root.bounds;
    self.web = [[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, b.size.width, b.size.height - bar)
                                  configuration:[[WKWebViewConfiguration alloc] init]];
    self.web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    self.web.navigationDelegate = self;
    self.web.UIDelegate = self;
    self.web.allowsBackForwardNavigationGestures = YES;
    [root addSubview:self.web];

    NSButton *back = [NSButton buttonWithTitle:@"Back" target:self.web action:@selector(goBack:)];
    NSButton *forward = [NSButton buttonWithTitle:@"Forward" target:self.web action:@selector(goForward:)];
    NSButton *home = [NSButton buttonWithTitle:@"Home" target:self action:@selector(goHome:)];
    CGFloat x = 10;
    for (NSButton *button in @[ back, forward, home ]) {
        [button sizeToFit];
        [button setFrameOrigin:NSMakePoint(x, b.size.height - bar + (bar - button.frame.size.height) / 2)];
        button.autoresizingMask = NSViewMaxXMargin | NSViewMinYMargin;
        x += button.frame.size.width + 4;
        [root addSubview:button];
    }
    self.status = [NSTextField labelWithString:@""];
    self.status.frame = NSMakeRect(x + 10, b.size.height - bar + 11, b.size.width - x - 22, 18);
    self.status.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
    self.status.textColor = NSColor.secondaryLabelColor;
    self.status.lineBreakMode = NSLineBreakByTruncatingTail;
    [root addSubview:self.status];

    [w center];
    [w setFrameAutosaveName:@"Archive"];
    return self;
}

- (void)hint { self.status.stringValue = @"Click a game’s disc, tape or play link to run it in Sapling."; }

- (void)open:(int)site {
    BOOL change = site != self.site || !self.web.URL;
    self.site = site;
    self.window.title = str(archiveSites[site].title);
    if (change) [self goHome:nil];
    [self.window makeKeyAndOrderFront:nil];
}
- (void)goHome:(id)sender {
    self.status.stringValue = @"Connecting…";
    [self.web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:str(archiveSites[self.site].home)]]];
}

// ---- following links ----

// Which archive an address belongs to, or -1.
- (int)siteOf:(NSURL *)u {
    NSString *h = u.host.lowercaseString;
    for (int i = 0; h && i < 2; i++) {
        NSString *host = str(archiveSites[i].host);
        if ([h isEqualToString:host] || [h hasSuffix:[@"." stringByAppendingString:host]]) return i;
    }
    return -1;
}

- (void)webView:(WKWebView *)w
    decidePolicyForNavigationAction:(WKNavigationAction *)a
                    decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    NSURL *u = a.request.URL;
    BOOL page = !a.targetFrame || a.targetFrame.isMainFrame;
    BOOL clicked = a.navigationType == WKNavigationTypeLinkActivated;
    if (page || clicked) {
        std::string found = imageInLink(u.absoluteString.UTF8String ?: "", true);
        if (!found.empty()) {
            decide(WKNavigationActionPolicyCancel);
            // The address may be relative, and may have spaces in it once decoded.
            NSString *s = [NSString stringWithUTF8String:found.c_str()];
            NSURL *image = s ? [NSURL URLWithString:s relativeToURL:u] : nil;
            if (!image && s) {
                NSMutableCharacterSet *ok = [NSCharacterSet.URLPathAllowedCharacterSet mutableCopy];
                [ok addCharactersInString:@"%:?=&"];
                image = [NSURL URLWithString:[s stringByAddingPercentEncodingWithAllowedCharacters:ok] relativeToURL:u];
            }
            [self fetch:image.absoluteURL name:nil];
            return;
        }
    }
    NSString *scheme = u.scheme.lowercaseString;
    BOOL http = [scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"];
    if (clicked && (!http || (page && [self siteOf:u] < 0))) {     // the rest of the web belongs in a real browser
        decide(WKNavigationActionPolicyCancel);
        if (http || [scheme isEqualToString:@"mailto"]) [NSWorkspace.sharedWorkspace openURL:u];
        return;
    }
    // Old pages still have plain http links to themselves, which macOS would refuse.
    if (a.targetFrame.isMainFrame && [scheme isEqualToString:@"http"] && [self siteOf:u] >= 0) {
        NSURLComponents *c = [NSURLComponents componentsWithURL:u resolvingAgainstBaseURL:YES];
        c.scheme = @"https";
        decide(WKNavigationActionPolicyCancel);
        [w loadRequest:[NSURLRequest requestWithURL:c.URL]];
        return;
    }
    decide(WKNavigationActionPolicyAllow);
}

// Downloads that don't look like it from their address
- (void)webView:(WKWebView *)w
    decidePolicyForNavigationResponse:(WKNavigationResponse *)r
                      decisionHandler:(void (^)(WKNavigationResponsePolicy))decide {
    BOOL attached = NO;
    if ([r.response isKindOfClass:NSHTTPURLResponse.class]) {
        NSString *d = [(NSHTTPURLResponse *)r.response valueForHTTPHeaderField:@"Content-Disposition"];
        attached = [d.lowercaseString hasPrefix:@"attachment"];
    }
    if (r.canShowMIMEType && !attached) { decide(WKNavigationResponsePolicyAllow); return; }
    decide(WKNavigationResponsePolicyCancel);
    [self fetch:r.response.URL name:r.response.suggestedFilename];
}

// Links that ask for a new window open in this one.
- (WKWebView *)webView:(WKWebView *)w
    createWebViewWithConfiguration:(WKWebViewConfiguration *)c
               forNavigationAction:(WKNavigationAction *)a
                    windowFeatures:(WKWindowFeatures *)f {
    if (a.request.URL) [w loadRequest:a.request];
    return nil;
}

- (void)webView:(WKWebView *)w didFinishNavigation:(WKNavigation *)n {
    // One archive may link to the other.
    int site = [self siteOf:w.URL];
    if (site >= 0) {
        self.site = site;
        self.window.title = str(archiveSites[site].title);
    }
    if (!self.task) [self hint];
}
- (void)webView:(WKWebView *)w didFailProvisionalNavigation:(WKNavigation *)n withError:(NSError *)e { [self failed:e]; }
- (void)webView:(WKWebView *)w didFailNavigation:(WKNavigation *)n withError:(NSError *)e { [self failed:e]; }
- (void)failed:(NSError *)e {
    // Stopping a page load to fetch a file ourselves counts as an "error" too.
    if (e.code == NSURLErrorCancelled || [e.domain isEqualToString:@"WebKitErrorDomain"]) return;
    self.status.stringValue = [NSString stringWithFormat:@"The archive can’t be reached: %@", e.localizedDescription];
}

// ---- fetching the one file that was clicked ----

- (void)fetch:(NSURL *)u name:(NSString *)name {
    NSString *scheme = u.scheme.lowercaseString;
    if (!u || !([scheme isEqualToString:@"https"] || [scheme isEqualToString:@"http"])) {
        self.status.stringValue = @"That link doesn’t lead to a disc Sapling can fetch.";
        return;
    }
    if ([scheme isEqualToString:@"http"]) {         // macOS insists on secure connections
        NSURLComponents *c = [NSURLComponents componentsWithURL:u resolvingAgainstBaseURL:YES];
        c.scheme = @"https";
        u = c.URL;
    }
    [self.task cancel];
    NSString *shown = name ?: u.lastPathComponent;
    self.status.stringValue = [NSString stringWithFormat:@"Fetching %@…", shown];
    NSMutableURLRequest *q = [NSMutableURLRequest requestWithURL:u cachePolicy:NSURLRequestUseProtocolCachePolicy timeoutInterval:30];
    if (self.web.URL && [self siteOf:u] == [self siteOf:self.web.URL]) [q setValue:self.web.URL.absoluteString forHTTPHeaderField:@"Referer"];
    __weak ArchiveWindow *weak = self;
    __block __weak NSURLSessionDataTask *mine = nil;
    NSURLSessionDataTask *t = [NSURLSession.sharedSession dataTaskWithRequest:q completionHandler:^(NSData *data, NSURLResponse *r, NSError *e) {
        dispatch_async(dispatch_get_main_queue(), ^{
            ArchiveWindow *me = weak;
            if (!me || (e && e.code == NSURLErrorCancelled)) return;
            if (me.task != mine) return;            // another click has replaced this one
            me.task = nil;
            [me finished:data response:r error:e name:name];
        });
    }];
    mine = t;
    self.task = t;
    [t resume];
}

- (void)finished:(NSData *)data response:(NSURLResponse *)r error:(NSError *)e name:(NSString *)name {
    NSInteger code = [r isKindOfClass:NSHTTPURLResponse.class] ? ((NSHTTPURLResponse *)r).statusCode : 200;
    if (e || code != 200) {
        self.status.stringValue = e ? [NSString stringWithFormat:@"The disc couldn’t be fetched: %@", e.localizedDescription]
                                    : [NSString stringWithFormat:@"The disc couldn’t be fetched: the site answered with error %ld.", long(code)];
        return;
    }
    NSString *file = name ?: r.suggestedFilename ?: r.URL.lastPathComponent;
    if (imageType(file.UTF8String ?: "").empty()) file = r.URL.lastPathComponent;
    // A web page in place of a disc is usually a "not found" notice.
    BOOL html = [r.MIMEType.lowercaseString hasPrefix:@"text/html"];
    if (html || data.length == 0 || data.length > (16u << 20) || imageType(file.UTF8String ?: "").empty()) {
        self.status.stringValue = @"That link didn’t give a disc or tape image that Sapling can use.";
        return;
    }
    self.status.stringValue = [NSString stringWithFormat:@"Fetched %@.", file];
    [self.client received:data named:file from:r.URL];
}
@end
