#include "boot.h"
#include "fx_theme_assets.h"

static EFI_SYSTEM_TABLE *system_table;
static const CHAR16 *volatile title = L" FX.RIP / SVM HYPERVISOR 2.0 (PROGRAMMABLE RING -1 SDK)\r\n";
static BOOLEAN g_boot_spoof = FALSE;

#define FX_MAX_GOP_HANDLES 8u
static EFI_GRAPHICS_OUTPUT_PROTOCOL *g_gop = NULL;
static EFI_GRAPHICS_OUTPUT_PROTOCOL *g_gop_list[FX_MAX_GOP_HANDLES];
static UINT32 g_gop_count = 0;
static EFI_GRAPHICS_OUTPUT_BLT_PIXEL *g_gop_backbuf = NULL;
static EFI_GRAPHICS_OUTPUT_BLT_PIXEL *g_bg_1080p = NULL;
static UINT32 g_decoded_bg_idx = 0xFFFFFFFFu;
static UINT32 g_gop_w = 0;
static UINT32 g_gop_h = 0;
static UINT32 g_selected_os = 0; // 0 = Windows, 1 = Arch Linux
static UINT32 g_bg_index = 0;    // 0 = 7jmooo, 1 = yqwmod, 2 = mlrdwk

#define FX_KEY_LEFT  0x8001u
#define FX_KEY_RIGHT 0x8002u

void *memset(void *p, int c, UINTN n) {
    volatile UINT8 *d = (volatile UINT8 *)p;
    while (n--) *d++ = (UINT8)c;
    return p;
}

void *memcpy(void *p, const void *q, UINTN n) {
    UINT8 *d = p; const UINT8 *s = q;
    while (n--) *d++ = *s++;
    return p;
}

void out(const CHAR16 *s) {
    system_table->ConOut->OutputString(system_table->ConOut, (CHAR16 *)s);
}

void out_ascii(const char *s) {
    CHAR16 buf[2];
    buf[1] = 0;
    while (*s) {
        buf[0] = (UINT8)*s++;
        out(buf);
    }
}

void hex(UINT64 n) {
    CHAR16 s[19]; UINTN i;
    s[0] = '0'; s[1] = 'x'; s[18] = 0;
    for (i = 0; i < 16; ++i) s[17-i] = L"0123456789ABCDEF"[(n >> (i*4)) & 15];
    out(s);
}

void dec(UINT64 n) {
    CHAR16 s[24];
    UINTN i = 23;
    s[i] = 0;
    if (n == 0) {
        out(L"0");
        return;
    }
    while (n > 0 && i > 0) {
        s[--i] = (CHAR16)(L'0' + (n % 10ull));
        n /= 10ull;
    }
    out(&s[i]);
}

static UINT16 key(void) {
    FX_INPUT *in = (FX_INPUT *)system_table->ConIn;
    FX_KEY k; UINTN index;
    for (;;) {
        EFI_STATUS status = in->ReadKey(in, &k);
        if (!EFI_ERROR(status)) {
            if (k.scan == 23) return 27;
            if (k.scan == 4 || k.scan == 1) return FX_KEY_LEFT;
            if (k.scan == 3 || k.scan == 2) return FX_KEY_RIGHT;
            return k.unicode;
        }
        if (status != (0x8000000000000000ull | 6)) return 27;
        status = ((FX_WAIT)system_table->BootServices->WaitForEvent)(1, &in->WaitForKey, &index);
        if (EFI_ERROR(status)) return 27;
    }
}

static UINT32 isqrt32(UINT32 n) {
    UINT32 x = n;
    UINT32 y = (x + 1u) >> 1;
    while (y < x) {
        x = y;
        y = (x + n / x) >> 1;
    }
    return x;
}

static void select_best_gop_mode(EFI_GRAPHICS_OUTPUT_PROTOCOL *gop) {
    UINT32 m, max_m, best_m = 0;
    UINT64 best_pixels = 0;
    BOOLEAN found_best = FALSE;

    if (!gop || !gop->Mode || !gop->QueryMode || !gop->SetMode) return;
    max_m = gop->Mode->MaxMode;

    for (m = 0; m < max_m; ++m) {
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = NULL;
        UINTN sz = 0;
        UINT64 pixels;
        if (EFI_ERROR(gop->QueryMode(gop, m, &sz, &info)) || !info) continue;
        if (info->HorizontalResolution < 640u || info->VerticalResolution < 480u) continue;
        if (info->HorizontalResolution > 3840u || info->VerticalResolution > 2160u) continue;
        if (info->HorizontalResolution == 1920u && info->VerticalResolution == 1080u) {
            best_m = m;
            found_best = TRUE;
            break;
        }
        pixels = (UINT64)info->HorizontalResolution * (UINT64)info->VerticalResolution;
        if (pixels > best_pixels) {
            best_pixels = pixels;
            best_m = m;
            found_best = TRUE;
        }
    }
    if (found_best && best_m != gop->Mode->Mode) {
        gop->SetMode(gop, best_m);
    }
}

static void init_gop(EFI_SYSTEM_TABLE *st) {
    static EFI_GUID gop_guid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    EFI_BOOT_SERVICES *bs = st->BootServices;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = NULL;
    EFI_HANDLE handles[32];
    UINTN sz = sizeof(handles);
    UINT64 buf_pa = 0, bg_pa = 0;
    UINTN pages, bg_pages, i, count;

    g_gop_count = 0;
    if (!EFI_ERROR(bs->HandleProtocol(st->ConsoleOutHandle, &gop_guid, (VOID **)&gop)) && gop && gop->Mode && gop->Mode->Info) {
        g_gop_list[g_gop_count++] = gop;
    }
    if (!EFI_ERROR(bs->LocateHandle(ByProtocol, &gop_guid, NULL, &sz, handles))) {
        count = sz / sizeof(EFI_HANDLE);
        for (i = 0; i < count && g_gop_count < FX_MAX_GOP_HANDLES; ++i) {
            EFI_GRAPHICS_OUTPUT_PROTOCOL *h_gop = NULL;
            if (!EFI_ERROR(bs->HandleProtocol(handles[i], &gop_guid, (VOID **)&h_gop)) && h_gop && h_gop->Mode && h_gop->Mode->Info) {
                UINT32 j;
                BOOLEAN dup = FALSE;
                for (j = 0; j < g_gop_count; ++j) {
                    if (g_gop_list[j] == h_gop) { dup = TRUE; break; }
                }
                if (!dup) g_gop_list[g_gop_count++] = h_gop;
            }
        }
    }
    if (g_gop_count == 0) return;

    for (i = 0; i < g_gop_count; ++i) {
        select_best_gop_mode(g_gop_list[i]);
    }
    gop = g_gop_list[0];

    g_gop_w = gop->Mode->Info->HorizontalResolution;
    g_gop_h = gop->Mode->Info->VerticalResolution;
    if (g_gop_w < 384u || g_gop_h < 200u || g_gop_w > 7680u || g_gop_h > 4320u) return;

    pages = ((UINTN)g_gop_w * (UINTN)g_gop_h * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL) + 4095u) >> 12;
    if (EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, pages, &buf_pa)) || !buf_pa) return;

    bg_pages = ((UINTN)FX_BG_W * (UINTN)FX_BG_H * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL) + 4095u) >> 12;
    if (EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, bg_pages, &bg_pa)) || !bg_pa) return;

    g_gop = gop;
    g_gop_backbuf = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)(UINTN)buf_pa;
    g_bg_1080p = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)(UINTN)bg_pa;
    g_decoded_bg_idx = 0xFFFFFFFFu;

    // Pick a random wallpaper on boot using TSC entropy
    {
        UINT64 tsc = __rdtsc();
        tsc ^= (tsc >> 6) ^ (tsc >> 17) ^ (tsc >> 29);
        g_bg_index = (UINT32)(tsc % 3ull);
    }
}

static void decode_current_bg(void) {
    const UINT8 *pal;
    const UINT8 *rle;
    UINTN rle_len, pos = 0, out_idx = 0;
    const UINTN total_px = (UINTN)FX_BG_W * (UINTN)FX_BG_H;
    const UINT32 *pal32;
    UINT32 *dst32;

    if (!g_bg_1080p || g_decoded_bg_idx == g_bg_index) return;

    if (g_bg_index == 1u) {
        pal = g_fx_pal_yqwmod;
        rle = g_fx_rle_yqwmod;
        rle_len = sizeof(g_fx_rle_yqwmod);
    } else if (g_bg_index == 2u) {
        pal = g_fx_pal_mlrdwk;
        rle = g_fx_rle_mlrdwk;
        rle_len = sizeof(g_fx_rle_mlrdwk);
    } else {
        pal = g_fx_pal_7jmooo;
        rle = g_fx_rle_7jmooo;
        rle_len = sizeof(g_fx_rle_7jmooo);
    }

    pal32 = (const UINT32 *)(const VOID *)pal;
    dst32 = (UINT32 *)(VOID *)g_bg_1080p;

    while (pos < rle_len && out_idx < total_px) {
        UINT8 token = rle[pos++];
        if (token < 128u) {
            UINTN count = (UINTN)token + 1u;
            while (count-- > 0 && pos < rle_len && out_idx < total_px) {
                dst32[out_idx++] = pal32[rle[pos++]];
            }
        } else {
            UINTN count = (UINTN)(token - 128u) + 3u;
            UINT32 color;
            if (pos >= rle_len) break;
            color = pal32[rle[pos++]];
            while (count-- > 0 && out_idx < total_px) {
                dst32[out_idx++] = color;
            }
        }
    }
    while (out_idx < total_px) {
        dst32[out_idx++] = 0u;
    }
    g_decoded_bg_idx = g_bg_index;
}

static void blend_rgb_pixel(EFI_GRAPHICS_OUTPUT_BLT_PIXEL *p, UINT32 fg_lum, UINT32 alpha) {
    UINT32 inv = 255u - alpha;
    UINT32 fg_term = fg_lum * alpha + 127u;
    p->Blue  = (UINT8)((p->Blue  * inv + fg_term) / 255u);
    p->Green = (UINT8)((p->Green * inv + fg_term) / 255u);
    p->Red   = (UINT8)((p->Red   * inv + fg_term) / 255u);
    p->Reserved = 0;
}

static void draw_os_card(UINT32 card_x, UINT32 card_y, BOOLEAN active,
                         const UINT8 *icon_mask, UINT32 icon_sz,
                         const UINT8 *lbl_mask) {
    const UINT32 card_w = 164u;
    const UINT32 card_h = 164u;
    const UINT32 radius_16 = 14u * 16u; // 14px radius in 16x subpixel units
    const UINT32 fill_lum = active ? 16u : 0u;
    const UINT32 fill_alpha = active ? 235u : 166u; // 0.92 vs 0.65
    const UINT32 bdr_lum = 255u;
    const UINT32 bdr_alpha = active ? 255u : 36u;   // 1.00 vs 0.14
    const UINT32 fg_lum = active ? 255u : 102u;     // #ffffff vs #666666
    UINT32 py, px;

    // 1. Rounded rectangle card body + 1px anti-aliased border
    for (py = 0; py < card_h; ++py) {
        UINT32 sy = card_y + py;
        if (sy >= g_gop_h) continue;
        for (px = 0; px < card_w; ++px) {
            UINT32 sx = card_x + px;
            UINT32 cx_16 = px * 16u + 8u;
            UINT32 cy_16 = py * 16u + 8u;
            UINT32 dx_16 = 0u, dy_16 = 0u;
            UINT32 dist_16 = 0u;
            UINT32 outer_cov = 255u;
            UINT32 inner_cov = 255u;

            if (sx >= g_gop_w) continue;

            if (cx_16 < radius_16) dx_16 = radius_16 - cx_16;
            else if (cx_16 > card_w * 16u - radius_16) dx_16 = cx_16 - (card_w * 16u - radius_16);

            if (cy_16 < radius_16) dy_16 = radius_16 - cy_16;
            else if (cy_16 > card_h * 16u - radius_16) dy_16 = cy_16 - (card_h * 16u - radius_16);

            if (dx_16 > 0u && dy_16 > 0u) {
                dist_16 = isqrt32(dx_16 * dx_16 + dy_16 * dy_16);
            } else {
                dist_16 = dx_16 > dy_16 ? dx_16 : dy_16;
            }

            // Outer edge at radius_16 (224), 1px AA ramp [216..232]
            if (dist_16 >= radius_16 + 8u) continue;
            if (dist_16 > radius_16 - 8u) {
                outer_cov = ((radius_16 + 8u - dist_16) * 255u) / 16u;
            }

            // Inner border edge at radius_16 - 16 (1px inset), 1px AA ramp
            if (dist_16 >= radius_16 - 8u) {
                inner_cov = 0u;
            } else if (dist_16 > radius_16 - 24u) {
                inner_cov = ((radius_16 - 8u - dist_16) * 255u) / 16u;
            }

            {
                EFI_GRAPHICS_OUTPUT_BLT_PIXEL *dst = &g_gop_backbuf[sy * g_gop_w + sx];
                UINT32 body_a = (fill_alpha * inner_cov) / 255u;
                UINT32 ring_cov = outer_cov > inner_cov ? (outer_cov - inner_cov) : 0u;
                UINT32 ring_a = (bdr_alpha * ring_cov) / 255u;

                if (body_a > 0u) blend_rgb_pixel(dst, fill_lum, body_a);
                if (ring_a > 0u) blend_rgb_pixel(dst, bdr_lum, ring_a);
            }
        }
    }

    // 2. Centered OS SVG Icon (54x54 inactive, 56x56 active)
    {
        UINT32 icon_x = card_x + (card_w - icon_sz) / 2u;
        UINT32 icon_y = card_y + 37u - (icon_sz - 54u) / 2u;
        for (py = 0; py < icon_sz; ++py) {
            UINT32 sy = icon_y + py;
            if (sy >= g_gop_h) continue;
            for (px = 0; px < icon_sz; ++px) {
                UINT32 sx = icon_x + px;
                UINT32 a = icon_mask[py * icon_sz + px];
                if (sx < g_gop_w && a > 0u) {
                    blend_rgb_pixel(&g_gop_backbuf[sy * g_gop_w + sx], fg_lum, a);
                }
            }
        }
    }

    // 3. Centered OS Name Label (120x22)
    {
        UINT32 lbl_x = card_x + (card_w - FX_LBL_W) / 2u;
        UINT32 lbl_y = card_y + 106u;
        for (py = 0; py < FX_LBL_H; ++py) {
            UINT32 sy = lbl_y + py;
            if (sy >= g_gop_h) continue;
            for (px = 0; px < FX_LBL_W; ++px) {
                UINT32 sx = lbl_x + px;
                UINT32 a = lbl_mask[py * FX_LBL_W + px];
                if (sx < g_gop_w && a > 0u) {
                    blend_rgb_pixel(&g_gop_backbuf[sy * g_gop_w + sx], fg_lum, a);
                }
            }
        }
    }
}

static void ui_draw_gop(void) {
    UINT32 x, y;
    UINT32 crop_w_fp, crop_h_fp, off_x_fp, off_y_fp;
    UINT32 row_x, row_y;

    if (!g_gop || !g_gop_backbuf || !g_bg_1080p) return;
    decode_current_bg();

    if (g_gop_w == FX_BG_W && g_gop_h == FX_BG_H) {
        // Fast 1:1 native 1920x1080 full-color copy
        memcpy(g_gop_backbuf, g_bg_1080p, (UINTN)FX_BG_W * (UINTN)FX_BG_H * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
    } else {
        // Aspect-preserving cover mapping (CSS background-size: cover) in 16.16 fixed point
        UINT32 max_w_fp = (FX_BG_W - 1u) << 16;
        UINT32 max_h_fp = (FX_BG_H - 1u) << 16;
        if ((UINT64)g_gop_w * (UINT64)FX_BG_H >= (UINT64)g_gop_h * (UINT64)FX_BG_W) {
            crop_w_fp = max_w_fp;
            crop_h_fp = (UINT32)(((UINT64)max_h_fp * (UINT64)g_gop_h * (UINT64)FX_BG_W) /
                                 ((UINT64)g_gop_w * (UINT64)FX_BG_H));
            if (crop_h_fp > max_h_fp) crop_h_fp = max_h_fp;
            off_x_fp = 0u;
            off_y_fp = (max_h_fp - crop_h_fp) >> 1;
        } else {
            crop_h_fp = max_h_fp;
            crop_w_fp = (UINT32)(((UINT64)max_w_fp * (UINT64)g_gop_w * (UINT64)FX_BG_H) /
                                 ((UINT64)g_gop_h * (UINT64)FX_BG_W));
            if (crop_w_fp > max_w_fp) crop_w_fp = max_w_fp;
            off_y_fp = 0u;
            off_x_fp = (max_w_fp - crop_w_fp) >> 1;
        }

        for (y = 0; y < g_gop_h; ++y) {
            UINT32 sy_fp = off_y_fp + (UINT32)(((UINT64)y * crop_h_fp) / (g_gop_h > 1u ? (g_gop_h - 1u) : 1u));
            UINT32 y0 = sy_fp >> 16;
            EFI_GRAPHICS_OUTPUT_BLT_PIXEL *row = &g_gop_backbuf[y * g_gop_w];
            const EFI_GRAPHICS_OUTPUT_BLT_PIXEL *src_row;
            if (y0 >= FX_BG_H) y0 = FX_BG_H - 1u;
            src_row = &g_bg_1080p[y0 * FX_BG_W];

            for (x = 0; x < g_gop_w; ++x) {
                UINT32 sx_fp = off_x_fp + (UINT32)(((UINT64)x * crop_w_fp) / (g_gop_w > 1u ? (g_gop_w - 1u) : 1u));
                UINT32 x0 = sx_fp >> 16;
                if (x0 >= FX_BG_W) x0 = FX_BG_W - 1u;
                row[x] = src_row[x0];
            }
        }
    }

    // 2. Centered OS cards: 164x164 each, 56px gap (total width 384px)
    row_x = (g_gop_w - 384u) / 2u;
    row_y = (g_gop_h - 164u) / 2u;

    draw_os_card(row_x, row_y, g_selected_os == 0u,
                 g_selected_os == 0u ? g_fx_icon_win_56 : g_fx_icon_win_54,
                 g_selected_os == 0u ? FX_ICON_ACT_SZ : FX_ICON_IDLE_SZ,
                 g_fx_lbl_win);

    draw_os_card(row_x + 164u + 56u, row_y, g_selected_os == 1u,
                 g_selected_os == 1u ? g_fx_icon_arch_56 : g_fx_icon_arch_54,
                 g_selected_os == 1u ? FX_ICON_ACT_SZ : FX_ICON_IDLE_SZ,
                 g_fx_lbl_arch);

    {
        UINT32 i;
        for (i = 0; i < g_gop_count; ++i) {
            EFI_GRAPHICS_OUTPUT_PROTOCOL *gop_i = g_gop_list[i];
            if (gop_i && gop_i->Mode && gop_i->Mode->Info &&
                gop_i->Mode->Info->HorizontalResolution == g_gop_w &&
                gop_i->Mode->Info->VerticalResolution == g_gop_h) {
                gop_i->Blt(gop_i, g_gop_backbuf, EfiBltBufferToVideo,
                           0, 0, 0, 0, g_gop_w, g_gop_h,
                           (UINTN)g_gop_w * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
            }
        }
    }
}

static BOOLEAN chainload_efi(EFI_HANDLE parent_image, EFI_BOOT_SERVICES *bs, const CHAR16 *efi_path) {
    static EFI_GUID fs_guid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    static EFI_GUID dp_guid = EFI_DEVICE_PATH_PROTOCOL_GUID;
    EFI_HANDLE handles[64];
    UINTN sz = sizeof(handles), count, i, chars = 0, path_bytes, node_len;

    if (EFI_ERROR(bs->LocateHandle(ByProtocol, &fs_guid, NULL, &sz, handles)))
        return FALSE;
    count = sz / sizeof(EFI_HANDLE);

    while (efi_path[chars]) chars++;
    path_bytes = (chars + 1u) * sizeof(CHAR16);
    node_len   = 4u + path_bytes;

    for (i = 0; i < count; ++i) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
        EFI_FILE_PROTOCOL *root = NULL, *f = NULL;
        EFI_DEV_PATH_HDR *dp = NULL;
        UINT8 *p, *w;
        UINTN dp_len;
        UINT8 full_dp[1024];
        EFI_HANDLE child = NULL;
        EFI_STATUS st_status;

        if (EFI_ERROR(bs->HandleProtocol(handles[i], &fs_guid, (VOID **)&fs)) || !fs)
            continue;
        if (EFI_ERROR(fs->OpenVolume(fs, &root)) || !root)
            continue;
        if (EFI_ERROR(root->Open(root, &f, (CHAR16 *)efi_path, EFI_FILE_MODE_READ, 0)) || !f) {
            root->Close(root);
            continue;
        }
        f->Close(f);
        root->Close(root);

        if (EFI_ERROR(bs->HandleProtocol(handles[i], &dp_guid, (VOID **)&dp)) || !dp)
            continue;

        p = (UINT8 *)dp;
        for (;;) {
            UINT16 nlen = (UINT16)(p[2] | (p[3] << 8));
            if (p[0] == 0x7Fu || nlen < 4u) break;
            p += nlen;
        }
        dp_len = (UINTN)(p - (UINT8 *)dp);
        if (dp_len + node_len + 4u > sizeof(full_dp))
            continue;

        w = full_dp;
        memcpy(w, dp, dp_len); w += dp_len;
        w[0] = 0x04u; w[1] = 0x04u;
        w[2] = (UINT8)(node_len & 0xFFu);
        w[3] = (UINT8)((node_len >> 8) & 0xFFu);
        memcpy(w + 4u, efi_path, path_bytes); w += node_len;
        w[0] = 0x7Fu; w[1] = 0xFFu; w[2] = 4u; w[3] = 0u;

        if (EFI_ERROR(bs->LoadImage(FALSE, parent_image, full_dp, NULL, 0, &child)) || !child)
            continue;

        out(L"[CHAINLOAD] Starting guest OS image: ");
        out(efi_path);
        out(L"\r\n");
        st_status = bs->StartImage(child, NULL, NULL);
        if (!EFI_ERROR(st_status)) return TRUE;
        out(L"[CHAINLOAD WARN] StartImage returned status: ");
        hex(st_status);
        out(L"\r\n");
    }
    return FALSE;
}

static void print_banner_and_menu(BOOLEAN ready) {
    char live_brand[49];
    svm_read_cpu_brand(live_brand);
    out(L"\r\n============================================================\r\n");
    out(title);
    out(L" C11 + x64 MASM | Programmable Ring -1 SVM & Hardware Engine\r\n"
        L"============================================================\r\n"
        L"[BOOT PASS] USB EFI application is executing.\r\n");
    out(L"Live CPUID Brand  : "); out_ascii(live_brand); out(L"\r\n");
    out(L"Boot Spoof Policy : ");
    if (g_boot_spoof) {
        out(L"ENABLED -> "); out_ascii(svm_get_brand_preset()); out(L"\r\n");
    } else {
        out(L"CLEAN / NEUTRAL (Program via C/ASM SDK in OS)\r\n");
    }
    out(L"Hypervisor Status : ");
    if (svm_is_resident()) out(L"ACTIVE IN RING -1\r\n");
    else if (ready)        out(L"READY (Standby in Ring 0)\r\n");
    else                   out(L"BLOCKED\r\n");

    out(L"\r\nCommands:\r\n"
        L"  W / Enter = Go Resident & Boot Windows (bootmgfw.efi)\r\n"
        L"  A         = Go Resident & Boot Arch Linux Directly (arch-linux.efi)\r\n"
        L"  G         = Go Resident & Boot GRUB (grubx64.efi)\r\n"
        L"  S         = Toggle Boot-Time CPU Brand Spoof (OFF/ON)\r\n"
        L"  C         = Cycle Boot Preset Name\r\n"
        L"  R         = Go Resident & Stay in Menu\r\n"
        L"  T         = Run Isolated 3-Phase SVM + NPT Self-Test\r\n"
        L"  Q / Esc   = Exit to Firmware\r\n"
        L"READY FOR KEY\r\n");
    ui_draw_gop();
}

static BOOLEAN str_eq_ascii(const char *a, const char *b) {
    while (*a || *b) {
        if (*a != *b) return FALSE;
        a++; b++;
    }
    return TRUE;
}

static BOOLEAN activate_and_verify_resident(EFI_HANDLE image, EFI_SYSTEM_TABLE *st, BOOLEAN force_spoof) {
    char current[49];
    UINT64 sig, exits = 0, spoofs = 0, info = 0;

    out(L"\r\n[HV] Installing persistent Ring -1 SVM engine & 512 GiB NPT...\r\n");
    if (!svm_go_resident(image, st, force_spoof)) {
        out(L"[HV FAIL] Could not enter resident Ring -1 mode.\r\n");
        return FALSE;
    }
    if (force_spoof) {
        fx_hypercall(FX_CMD_SET_BRAND, (UINT64)svm_get_brand_preset(), 0, 0, NULL, NULL, NULL);
    }
    svm_read_cpu_brand(current);
    sig = fx_hypercall(FX_CMD_PING, 0, 0, 0, &exits, &spoofs, &info);
    if (sig != FX_HV_SIG) {
        out(L"[HV FAIL] Handshake signature mismatch: "); hex(sig); out(L"\r\n");
        return FALSE;
    }
    out(L"[RESIDENT PASS] Hypervisor active in Ring -1! Handshake="); hex(sig); out(L"\r\n");
    if (force_spoof) {
        if (!str_eq_ascii(current, svm_get_brand_preset())) {
            out(L"[SPOOF FAIL] CPUID brand mismatch: "); out_ascii(current); out(L"\r\n");
            return FALSE;
        }
        out(L"[SPOOF PASS] Live Guest CPUID Brand: "); out_ascii(current); out(L"\r\n");
    } else {
        out(L"[NEUTRAL PASS] Guest CPUID Brand (Unmodified): "); out_ascii(current); out(L"\r\n");
    }
    out(L"[TELEMETRY] #VMEXITs="); dec(exits);
    out(L" | Active Spoofs="); dec(spoofs);
    out(L" | VMRUN CPUs="); dec((info >> 16) & 0xFFFFu);
    out(L"/"); dec(info & 0xFFFFu); out(L"\r\n");
    return TRUE;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    BOOLEAN ready;
    UINT16 k;
    if (!st || !st->ConOut || !st->ConIn || !st->BootServices)
        return 0x8000000000000002ull;
    system_table = st;
    st->ConOut->SetAttribute(st->ConOut, 0x0f);
    st->ConOut->ClearScreen(st->ConOut);

    init_gop(st);
    ready = svm_probe();
    print_banner_and_menu(ready);

    for (;;) {
        k = key();
        if (k == 'q' || k == 'Q' || k == 27) break;

        if (k == FX_KEY_LEFT || k == FX_KEY_RIGHT || k == '\t') {
            g_selected_os = (g_selected_os == 0u) ? 1u : 0u;
            ui_draw_gop();
            continue;
        }

        if (k == 'b' || k == 'B') {
            g_bg_index = (g_bg_index + 1u) % 3u;
            ui_draw_gop();
            continue;
        }

        if (k == 's' || k == 'S') {
            g_boot_spoof = !g_boot_spoof;
            if (svm_is_resident()) {
                fx_hypercall(FX_CMD_SET_BRAND,
                             g_boot_spoof ? (UINT64)svm_get_brand_preset() : 0ull,
                             0, 0, NULL, NULL, NULL);
            }
            st->ConOut->ClearScreen(st->ConOut);
            print_banner_and_menu(ready);
            continue;
        }

        if (k == 'c' || k == 'C') {
            svm_cycle_brand_preset();
            g_boot_spoof = TRUE;
            if (svm_is_resident()) {
                fx_hypercall(FX_CMD_SET_BRAND, (UINT64)svm_get_brand_preset(), 0, 0, NULL, NULL, NULL);
            }
            st->ConOut->ClearScreen(st->ConOut);
            print_banner_and_menu(ready);
            continue;
        }

        if (k == 'r' || k == 'R') {
            if (!ready) {
                out(L"[BLOCKED] Hardware / firmware prerequisites failed.\r\n");
            } else {
                activate_and_verify_resident(image, st, TRUE);
            }
            out(L"READY FOR KEY\r\n");
            ui_draw_gop();
            continue;
        }

        if (k == '\r' || k == '\n') {
            k = (g_selected_os == 0u) ? (UINT16)'w' : (UINT16)'a';
        }

        if (k == 'w' || k == 'W') {
            g_selected_os = 0u;
            ui_draw_gop();
            if (!ready) {
                out(L"[BLOCKED] Hardware / firmware prerequisites failed.\r\nREADY FOR KEY\r\n");
                ui_draw_gop();
                continue;
            }
            if (activate_and_verify_resident(image, st, g_boot_spoof)) {
                if (!chainload_efi(image, st->BootServices, L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi")) {
                    out(L"[CHAINLOAD] bootmgfw.efi not found on ESP; returning resident guest to firmware.\r\n");
                    return EFI_SUCCESS;
                }
            }
            out(L"READY FOR KEY\r\n");
            ui_draw_gop();
            continue;
        }

        if (k == 'a' || k == 'A') {
            g_selected_os = 1u;
            ui_draw_gop();
            if (!ready) {
                out(L"[BLOCKED] Hardware / firmware prerequisites failed.\r\nREADY FOR KEY\r\n");
                ui_draw_gop();
                continue;
            }
            if (activate_and_verify_resident(image, st, g_boot_spoof)) {
                if (!chainload_efi(image, st->BootServices, L"\\EFI\\Linux\\arch-linux.efi")) {
                    out(L"[CHAINLOAD] arch-linux.efi not found on ESP; returning resident guest to firmware.\r\n");
                    return EFI_SUCCESS;
                }
            }
            out(L"READY FOR KEY\r\n");
            ui_draw_gop();
            continue;
        }

        if (k == 'g' || k == 'G') {
            if (!ready) {
                out(L"[BLOCKED] Hardware / firmware prerequisites failed.\r\nREADY FOR KEY\r\n");
                ui_draw_gop();
                continue;
            }
            if (activate_and_verify_resident(image, st, g_boot_spoof)) {
                if (!chainload_efi(image, st->BootServices, L"\\EFI\\GRUB\\grubx64.efi")) {
                    out(L"[CHAINLOAD] grubx64.efi not found on ESP; returning resident guest to firmware.\r\n");
                    return EFI_SUCCESS;
                }
            }
            out(L"READY FOR KEY\r\n");
            ui_draw_gop();
            continue;
        }

        if (k == 't' || k == 'T') {
            if (!ready) {
                out(L"[BLOCKED] Hardware / firmware prerequisites failed.\r\n");
            } else if (svm_is_resident()) {
                out(L"[SKIP] Isolated 3-phase test requires Ring 0 standby (run T before R).\r\n");
            } else {
                st->ConOut->ClearScreen(st->ConOut);
                out(L"\r\n[TEST] Starting bounded guest; host disk access is not provided.\r\n");
                if (svm_test(st->BootServices))
                    out(L"[SVM PASS] Guest ran, CPUID intercepted, hypercall verified.\r\n"
                        L"[NPT PASS] Guest write verified; unmapped read blocked.\r\n"
                        L"[RESTORED] Host SVM registers restored; test memory released.\r\n");
                else
                    out(L"[SVM FAIL] Test did not pass. Photograph the diagnostics above.\r\n");
            }
            out(L"T = repeat test   Q / Esc = return to firmware\r\nREADY FOR KEY\r\n");
            ui_draw_gop();
        }
    }
    if (svm_is_resident()) {
        out(L"[EXIT] Returning to firmware with Ring -1 Hypervisor ACTIVE.\r\n");
    } else {
        out(L"[EXIT] Returning to firmware. No resident hypervisor remains.\r\n");
    }
    return EFI_SUCCESS;
}
