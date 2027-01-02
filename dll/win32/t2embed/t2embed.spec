@ stdcall TTCharToUnicode(ptr ptr long ptr long long)
@ stdcall TTDeleteEmbeddedFont(ptr long ptr)
@ stdcall TTEmbedFont(ptr long long ptr ptr ptr ptr ptr long long ptr)
@ stdcall -arch=win64 TTEmbedFontEx(ptr long long ptr ptr ptr ptr ptr long long ptr)
@ stdcall TTEmbedFontFromFileA(ptr str long long long ptr ptr ptr ptr ptr long long ptr)
@ stdcall TTEnableEmbeddingForFacename(str long)
@ stdcall TTGetEmbeddedFontInfo(long ptr long ptr ptr ptr ptr)
@ stdcall TTGetEmbeddingType(ptr ptr)
@ stdcall -arch=win64 TTGetNewFontName(ptr ptr long ptr long)
@ stdcall TTIsEmbeddingEnabled(ptr ptr)
@ stdcall TTIsEmbeddingEnabledForFacename(str ptr)
@ stdcall TTLoadEmbeddedFont(ptr long ptr long ptr ptr ptr wstr str ptr)
@ stdcall TTRunValidationTests(ptr ptr)
@ stdcall -arch=win64 TTRunValidationTestsEx(ptr ptr)
@ stdcall -arch=i386 _TTCharToUnicode@24(ptr ptr long ptr long long) TTCharToUnicode
@ stdcall -arch=i386 _TTDeleteEmbeddedFont@12(ptr long ptr) TTDeleteEmbeddedFont
@ stdcall -arch=i386 _TTEmbedFont@44(ptr long long ptr ptr ptr ptr ptr long long ptr) TTEmbedFont
@ stdcall -arch=i386 _TTEmbedFontFromFileA@52(ptr str long long long ptr ptr ptr ptr ptr long long ptr) TTEmbedFontFromFileA
@ stdcall -arch=i386 _TTEnableEmbeddingForFacename@8(str long) TTEnableEmbeddingForFacename
@ stdcall -arch=i386 _TTGetEmbeddedFontInfo@28(long ptr long ptr ptr ptr ptr) TTGetEmbeddedFontInfo
@ stdcall -arch=i386 _TTGetEmbeddingType@8(ptr ptr) TTGetEmbeddingType
@ stdcall -arch=i386 _TTIsEmbeddingEnabled@8(ptr ptr) TTIsEmbeddingEnabled
@ stdcall -arch=i386 _TTIsEmbeddingEnabledForFacename@8(str ptr) TTIsEmbeddingEnabledForFacename
@ stdcall -arch=i386 _TTLoadEmbeddedFont@40(ptr long ptr long ptr ptr ptr wstr str ptr) TTLoadEmbeddedFont
@ stdcall -arch=i386 _TTRunValidationTests@8(ptr ptr) TTRunValidationTests
@ stdcall -arch=i386 TTEmbedFontEx(ptr long long ptr ptr ptr ptr ptr long long ptr)
@ stdcall -arch=i386 TTRunValidationTestsEx(ptr ptr)
@ stdcall -arch=i386 TTGetNewFontName(ptr ptr long ptr long)
