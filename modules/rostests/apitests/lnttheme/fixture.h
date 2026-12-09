/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fixture theme of the theme engine tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static const char FixtureColors[] =
    "[Colors:Window]\n"
    "BackgroundNormal=10,20,30\n"
    "BackgroundAlternate=40,50,60\n"
    "ForegroundNormal=230,231,232\n"
    "ForegroundInactive=150,151,152\n"
    "\n"
    "[Colors:View]\n"
    "BackgroundNormal=#102030\n"
    "ForegroundNormal=1,2,3\n"
    "\n"
    "[Colors:Selection]\n"
    "BackgroundNormal=200,100,50\n"
    "ForegroundNormal=255,255,255\n"
    "\n"
    "[Colors:Button]\n"
    "BackgroundNormal=60,70,80\n"
    "ForegroundNormal=240,240,240\n"
    "DecorationHover=12,34,56\n"
    "\n"
    "[General]\n"
    "Name=Test Scheme\n"
    "Name[fr]=Schema de test\n"
    "\n"
    "[KDE]\n"
    "contrast=4\n"
    "\n"
    "[WM]\n"
    "activeBackground=5,6,7\n";

static const char FixtureMetadata[] =
    "{\n"
    " \"KPlugin\": {\n"
    "  \"Authors\": [ { \"Email\": \"author@example.org\", \"Name\": \"Fixture Author\" } ],\n"
    "  \"Description\": \"\\\"Name\\\": not this one\",\n"
    "  \"Id\": \"fixture\",\n"
    "  \"Name\": \"Fix\\u0074ure\",\n"
    "  \"Name[fr]\": \"Fixture fr\"\n"
    " },\n"
    " \"X-Plasma-APIVersion\": \"2\"\n"
    "}\n";

static const char FixtureFrame[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"200\" height=\"60\">\n"
    "<style id=\"current-color-scheme\" type=\"text/css\">.ColorScheme-Background{color:#000000;}</style>\n"
    "<rect id=\"topleft\" x=\"0\" y=\"0\" width=\"4\" height=\"4\" fill=\"#ff0000\"/>\n"
    "<g id=\"top\"><rect x=\"4\" y=\"0\" width=\"11\" height=\"4\" fill=\"#00ff00\"/><rect x=\"15\" y=\"0\" width=\"11\" height=\"4\" fill=\"#008080\"/></g>\n"
    "<rect id=\"topright\" x=\"26\" y=\"0\" width=\"4\" height=\"4\" fill=\"#0000ff\"/>\n"
    "<rect id=\"left\" x=\"0\" y=\"4\" width=\"4\" height=\"22\" fill=\"#ffff00\"/>\n"
    "<rect id=\"center\" class=\"ColorScheme-Background\" x=\"4\" y=\"4\" width=\"22\" height=\"22\" style=\"fill:currentColor\"/>\n"
    "<rect id=\"right\" x=\"26\" y=\"4\" width=\"4\" height=\"22\" fill=\"#00ffff\"/>\n"
    "<rect id=\"bottomleft\" x=\"0\" y=\"26\" width=\"4\" height=\"4\" fill=\"#800000\"/>\n"
    "<rect id=\"bottom\" x=\"4\" y=\"26\" width=\"22\" height=\"4\" fill=\"#008000\"/>\n"
    "<rect id=\"bottomright\" x=\"26\" y=\"26\" width=\"4\" height=\"4\" fill=\"#000080\"/>\n"
    "<rect id=\"hint-top-margin\" x=\"40\" y=\"0\" width=\"1\" height=\"6\" fill=\"none\"/>\n"
    "<g transform=\"translate(100,0)\">\n"
    "<rect id=\"pressed-topleft\" x=\"0\" y=\"0\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-top\" x=\"4\" y=\"0\" width=\"22\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-topright\" x=\"26\" y=\"0\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-left\" x=\"0\" y=\"4\" width=\"4\" height=\"22\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-center\" x=\"4\" y=\"4\" width=\"22\" height=\"22\" fill=\"#ff00ff\"/>\n"
    "<rect id=\"pressed-right\" x=\"26\" y=\"4\" width=\"4\" height=\"22\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-bottomleft\" x=\"0\" y=\"26\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-bottom\" x=\"4\" y=\"26\" width=\"22\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-bottomright\" x=\"26\" y=\"26\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "</g>\n"
    "</svg>\n";

static const char FixtureStretch[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"200\" height=\"60\">\n"
    "<style id=\"current-color-scheme\" type=\"text/css\">.ColorScheme-Background{color:#000000;}</style>\n"
    "<rect id=\"topleft\" x=\"0\" y=\"0\" width=\"4\" height=\"4\" fill=\"#ff0000\"/>\n"
    "<g id=\"top\"><rect x=\"4\" y=\"0\" width=\"11\" height=\"4\" fill=\"#00ff00\"/><rect x=\"15\" y=\"0\" width=\"11\" height=\"4\" fill=\"#008080\"/></g>\n"
    "<rect id=\"topright\" x=\"26\" y=\"0\" width=\"4\" height=\"4\" fill=\"#0000ff\"/>\n"
    "<rect id=\"left\" x=\"0\" y=\"4\" width=\"4\" height=\"22\" fill=\"#ffff00\"/>\n"
    "<rect id=\"center\" class=\"ColorScheme-Background\" x=\"4\" y=\"4\" width=\"22\" height=\"22\" style=\"fill:currentColor\"/>\n"
    "<rect id=\"right\" x=\"26\" y=\"4\" width=\"4\" height=\"22\" fill=\"#00ffff\"/>\n"
    "<rect id=\"bottomleft\" x=\"0\" y=\"26\" width=\"4\" height=\"4\" fill=\"#800000\"/>\n"
    "<rect id=\"bottom\" x=\"4\" y=\"26\" width=\"22\" height=\"4\" fill=\"#008000\"/>\n"
    "<rect id=\"bottomright\" x=\"26\" y=\"26\" width=\"4\" height=\"4\" fill=\"#000080\"/>\n"
    "<rect id=\"hint-stretch-borders\" x=\"50\" y=\"0\" width=\"1\" height=\"1\" fill=\"none\"/><rect id=\"hint-no-border-padding\" x=\"52\" y=\"0\" width=\"1\" height=\"1\" fill=\"none\"/><rect id=\"hint-top-margin\" x=\"40\" y=\"0\" width=\"1\" height=\"6\" fill=\"none\"/>\n"
    "<g transform=\"translate(100,0)\">\n"
    "<rect id=\"pressed-topleft\" x=\"0\" y=\"0\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-top\" x=\"4\" y=\"0\" width=\"22\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-topright\" x=\"26\" y=\"0\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-left\" x=\"0\" y=\"4\" width=\"4\" height=\"22\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-center\" x=\"4\" y=\"4\" width=\"22\" height=\"22\" fill=\"#ff00ff\"/>\n"
    "<rect id=\"pressed-right\" x=\"26\" y=\"4\" width=\"4\" height=\"22\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-bottomleft\" x=\"0\" y=\"26\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-bottom\" x=\"4\" y=\"26\" width=\"22\" height=\"4\" fill=\"#ffffff\"/>\n"
    "<rect id=\"pressed-bottomright\" x=\"26\" y=\"26\" width=\"4\" height=\"4\" fill=\"#ffffff\"/>\n"
    "</g>\n"
    "</svg>\n";

static const char FixtureRules[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"100\" height=\"60\">\n"
    "<style id=\"current-color-scheme\" type=\"text/css\">.ColorScheme-Text{color:#000000;}</style>\n"
    "<rect id=\"hint-compose-over-border\" x=\"90\" y=\"0\" width=\"1\" height=\"1\" fill=\"none\"/>\n"
    "<rect id=\"center\" x=\"4\" y=\"4\" width=\"22\" height=\"22\" style=\"color:#123456;fill:currentColor\"/>\n"
    "<rect id=\"topleft\" x=\"0\" y=\"0\" width=\"4\" height=\"4.00001\" fill=\"#ff0000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"top\" x=\"4\" y=\"0\" width=\"22\" height=\"4.00001\" fill=\"#00ff00\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"topright\" x=\"26\" y=\"0\" width=\"4\" height=\"4.00001\" fill=\"#0000ff\" fill-opacity=\"0.5\"/>\n"
    "<image id=\"left\" x=\"0\" y=\"4\" width=\"4\" height=\"22\" xlink:href=\"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAACCAYAAACZgbYnAAAAEklEQVR42mP438Dwn4GB4f9/ABX4BH1ujPG/AAAAAElFTkSuQmCC\"/>\n"
    "<rect id=\"right\" x=\"26\" y=\"4\" width=\"4\" height=\"22\" fill=\"#ffff00\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"bottomleft\" x=\"0\" y=\"26\" width=\"4\" height=\"4\" fill=\"#800000\"/>\n"
    "<rect id=\"bottom\" x=\"4\" y=\"26\" width=\"22\" height=\"4\" fill=\"#008000\" fill-opacity=\"0.25\"/>\n"
    "<rect id=\"bottomright\" x=\"26\" y=\"26\" width=\"4\" height=\"4\" fill=\"#000080\"/>\n"
    "<rect id=\"mask-center\" x=\"44\" y=\"4\" width=\"22\" height=\"22\" fill=\"#000000\"/>\n"
    "<rect id=\"mask-top\" x=\"44\" y=\"0\" width=\"22\" height=\"4\" fill=\"#000000\"/>\n"
    "<rect id=\"mask-left\" x=\"40\" y=\"4\" width=\"4\" height=\"22\" fill=\"#000000\"/>\n"
    "<rect id=\"mask-right\" x=\"66\" y=\"4\" width=\"4\" height=\"22\" fill=\"#000000\"/>\n"
    "<rect id=\"mask-bottom\" x=\"44\" y=\"26\" width=\"22\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "</svg>\n";

static const char FixtureFidelity[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"200\" height=\"100\">\n"
    "<rect id=\"square-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" rx=\"0\" ry=\"4\" fill=\"#ff0000\"/>\n"
    "<path id=\"curve-topleft\" d=\"M 20,21 C 20,20.447715 20.447715,20 21,20 L 21,21 Z\" fill=\"#000000\"/>\n"
    "<rect id=\"curve-top\" x=\"21\" y=\"20\" width=\"8\" height=\"1\" fill=\"#000000\"/>\n"
    "<path id=\"curve-topright\" d=\"M 30,21 C 30,20.447715 29.552285,20 29,20 L 29,21 Z\" fill=\"#000000\"/>\n"
    "<rect id=\"curve-left\" x=\"20\" y=\"21\" width=\"1\" height=\"8\" fill=\"#000000\"/>\n"
    "<rect id=\"curve-center\" x=\"21\" y=\"21\" width=\"8\" height=\"8\" fill=\"#808080\"/>\n"
    "<rect id=\"curve-right\" x=\"29\" y=\"21\" width=\"1\" height=\"8\" fill=\"#000000\"/>\n"
    "<path id=\"curve-bottomleft\" d=\"M 20,29 C 20,29.552285 20.447715,30 21,30 L 21,29 Z\" fill=\"#000000\"/>\n"
    "<rect id=\"curve-bottom\" x=\"21\" y=\"29\" width=\"8\" height=\"1\" fill=\"#000000\"/>\n"
    "<path id=\"curve-bottomright\" d=\"M 30,29 C 30,29.552285 29.552285,30 29,30 L 29,29 Z\" fill=\"#000000\"/>\n"
    "<rect id=\"seam-topleft\" x=\"40\" y=\"0\" width=\"3\" height=\"3\" fill=\"#ff0000\"/>\n"
    "<rect id=\"seam-top\" x=\"43\" y=\"0\" width=\"10\" height=\"3\" fill=\"#00ff00\"/>\n"
    "<rect id=\"seam-topright\" x=\"53\" y=\"0\" width=\"3\" height=\"3\" fill=\"#0000ff\"/>\n"
    "<rect id=\"seam-left\" x=\"40\" y=\"3\" width=\"3\" height=\"10\" fill=\"#ffff00\"/>\n"
    "<rect id=\"seam-center\" x=\"43\" y=\"3\" width=\"10\" height=\"10\" fill=\"#808080\"/>\n"
    "<rect id=\"seam-right\" x=\"53\" y=\"3\" width=\"3\" height=\"10\" fill=\"#00ffff\"/>\n"
    "<rect id=\"seam-bottomleft\" x=\"40\" y=\"13\" width=\"3\" height=\"3\" fill=\"#800000\"/>\n"
    "<rect id=\"seam-bottom\" x=\"43\" y=\"13\" width=\"10\" height=\"3\" fill=\"#008000\"/>\n"
    "<rect id=\"seam-bottomright\" x=\"53\" y=\"13\" width=\"3\" height=\"3\" fill=\"#000080\"/>\n"
    "<g id=\"image-center\"><image x=\"70\" y=\"0\" width=\"3\" height=\"4\" xlink:href=\"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAEUlEQVR42mP4z8DwH4QZYAwAR8oH+Rq28akAAAAASUVORK5CYII=\"/><rect x=\"73\" y=\"0\" width=\"1\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/></g>\n"
    "</svg>\n";

static const unsigned char FixturePacked[] = {
    0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xff, 0x6d, 0x8c,
    0x41, 0x0e, 0xc2, 0x30, 0x0c, 0x04, 0xbf, 0x62, 0x2d, 0xf7, 0xda, 0x2a,
    0x08, 0x09, 0x14, 0xe7, 0x33, 0x6d, 0x48, 0x22, 0x85, 0x82, 0x52, 0x0b,
    0x97, 0xdf, 0x43, 0x39, 0x73, 0x59, 0xcd, 0x61, 0x66, 0xc3, 0xfa, 0xca,
    0xb4, 0xdd, 0xdb, 0xb2, 0x2a, 0x8a, 0xd9, 0xf3, 0xca, 0xec, 0xee, 0x83,
    0x1f, 0x87, 0x47, 0xcf, 0x3c, 0x8a, 0x08, 0x7f, 0x0d, 0x90, 0xd7, 0xd9,
    0x8a, 0xe2, 0x02, 0x2a, 0xa9, 0xe6, 0x62, 0x3b, 0xc6, 0xd0, 0xd3, 0x64,
    0x54, 0x67, 0xc5, 0x94, 0x16, 0x4b, 0x1d, 0xb4, 0x29, 0x04, 0xf4, 0xfe,
    0xed, 0xbf, 0x84, 0x6e, 0xb5, 0x35, 0xc5, 0x61, 0x94, 0x93, 0x9c, 0x05,
    0x1c, 0xc3, 0x7e, 0x1f, 0x3f, 0x03, 0x82, 0x03, 0x2d, 0x86, 0x00, 0x00,
    0x00
};
