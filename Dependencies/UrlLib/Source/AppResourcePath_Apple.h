#pragma once

#import <Foundation/Foundation.h>

namespace UrlLib::Detail
{
    inline NSString* AppResourcePath(NSBundle* bundle, NSString* relativePath)
    {
        if (relativePath.length == 0 || [relativePath hasPrefix:@"/"])
        {
            return nil;
        }
        NSURL* root = bundle.resourceURL.URLByStandardizingPath.URLByResolvingSymlinksInPath;
        if (root == nil)
        {
            return nil;
        }

        // Keep bundle localization precedence. NSBundle caches missing paths, so a
        // repaired resource needs a fresh filesystem lookup when that search fails.
        NSString* bundled = [bundle pathForResource:relativePath ofType:nil];
        NSURL* candidate = bundled != nil ? [NSURL fileURLWithPath:bundled] : [root URLByAppendingPathComponent:relativePath];
        candidate = candidate.URLByStandardizingPath.URLByResolvingSymlinksInPath;
        NSString* path = candidate.path;
        NSString* prefix = [root.path stringByAppendingString:@"/"];
        if (![path hasPrefix:prefix] || ![[NSFileManager defaultManager] fileExistsAtPath:path])
        {
            return nil;
        }
        return path;
    }
}
