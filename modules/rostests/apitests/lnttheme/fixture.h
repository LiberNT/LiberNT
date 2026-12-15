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

static const char FixtureParity[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"200\" height=\"100\">\n"
    "<g id=\"hair-center\"><rect width=\"16\" height=\"12\" fill=\"#f0f0f0\"/><rect x=\"1.5\" y=\"1.5\" width=\"13\" height=\"9\" fill=\"none\" stroke=\"#202020\" stroke-width=\"1\"/><circle cx=\"8\" cy=\"6\" r=\"3.3\" fill=\"none\" stroke=\"#c03030\" stroke-width=\"0.8\"/></g>\n"
    "<g id=\"join-center\" transform=\"translate(20,0)\"><rect width=\"16\" height=\"12\" fill=\"#f0f0f0\"/><path d=\"M 2.5,6 L 6,9.5 L 13.5,2.5\" fill=\"none\" stroke=\"#1d99f3\" stroke-width=\"2\" stroke-linecap=\"square\" stroke-linejoin=\"miter\"/></g>\n"
    "<g id=\"cap-center\" transform=\"translate(40,0)\"><rect width=\"16\" height=\"12\" fill=\"#f0f0f0\"/><path d=\"M 3,3 L 13,9 M 13,3 L 3,9\" fill=\"none\" stroke=\"#232629\" stroke-width=\"1.5\" stroke-linecap=\"round\"/></g>\n"
    "<g id=\"ellipse-center\" transform=\"translate(60,0)\"><rect width=\"16\" height=\"12\" fill=\"#f0f0f0\"/><circle cx=\"8\" cy=\"6\" r=\"4.7\" fill=\"#3daee9\"/><ellipse cx=\"8\" cy=\"6\" rx=\"6.3\" ry=\"2.1\" fill=\"none\" stroke=\"#da4453\" stroke-width=\"1.3\"/></g>\n"
    "<g id=\"alpha-center\" transform=\"translate(80,0)\"><rect width=\"16\" height=\"12\" fill=\"#f0f0f0\"/><path d=\"M 3,2 L 12,3 L 9,10 Z\" opacity=\"0.446\" fill=\"#000000\" stroke=\"#000000\" stroke-width=\"0.636\" stroke-linejoin=\"round\"/></g>\n"
    "<g id=\"tint-center\" transform=\"translate(100,0)\"><rect width=\"16\" height=\"12\" fill=\"#ffffff\" fill-opacity=\"0.3\"/><rect x=\"2\" y=\"2\" width=\"6\" height=\"8\" fill=\"#da4453\" fill-opacity=\"0.446\"/><rect x=\"8\" y=\"2\" width=\"6\" height=\"8\" fill=\"#1d99f3\" opacity=\"0.35\"/><rect x=\"5\" y=\"4\" width=\"6\" height=\"4\" fill=\"#27ae60\" fill-opacity=\"0.75\" opacity=\"0.6\"/></g>\n"
    "<linearGradient id=\"ramp\" x1=\"0\" y1=\"0\" x2=\"16\" y2=\"0\" gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" stop-color=\"#000000\" stop-opacity=\"0\"/><stop offset=\"0.6\" stop-color=\"#000000\" stop-opacity=\"0.49803922\"/><stop offset=\"1\" stop-color=\"#1d99f3\" stop-opacity=\"1\"/></linearGradient>\n"
    "<g id=\"ramp-center\" transform=\"translate(120,0)\"><rect width=\"16\" height=\"12\" fill=\"url(#ramp)\" opacity=\"0.7\"/></g>\n"
    "<g opacity=\"0.5\"><g id=\"inner-center\" transform=\"translate(140,0)\"><rect width=\"16\" height=\"12\" fill=\"#27ae60\"/><rect x=\"4\" y=\"3\" width=\"8\" height=\"6\" fill=\"#ffffff\"/></g></g>\n"
    "</svg>\n";

static const char FixtureElements[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" id=\"sheet\" width=\"300\" height=\"100\">\n"
    "<rect id=\"dot\" x=\"0\" y=\"0\" width=\"8\" height=\"8\" fill=\"#da4453\"/>\n"
    "<rect id=\"16-16-dot\" x=\"10\" y=\"0\" width=\"16\" height=\"16\" fill=\"#27ae60\"/>\n"
    "<rect id=\"32-32-dot\" x=\"30\" y=\"0\" width=\"32\" height=\"32\" fill=\"#1d99f3\"/>\n"
    "<g transform=\"rotate(30 80 10)\"><rect id=\"tilt\" x=\"72\" y=\"4\" width=\"16\" height=\"12\" fill=\"#f67400\"/></g>\n"
    "<g id=\"unknown\" transform=\"translate(100,0)\"><rect width=\"16\" height=\"12\" fill=\"#f0f0f0\"/><foo><rect x=\"3\" y=\"3\" width=\"10\" height=\"6\" fill=\"#9b59b6\"/></foo></g>\n"
    "<g id=\"hollow\" transform=\"translate(120,0)\"><g/><rect x=\"4\" y=\"2\" width=\"12\" height=\"10\" fill=\"#3daee9\"/></g>\n"
    "<path id=\"stroked\" d=\"M 143,3 L 155,9 L 143,9\" fill=\"none\" stroke=\"#232629\" stroke-width=\"3\" stroke-linejoin=\"round\"/>\n"
    "<path id=\"curvy\" d=\"M 162,10 C 162,0 178,0 178,10 Z\" fill=\"#27ae60\"/>\n"
    "<path id=\"arc\" d=\"M 184,8 A 6,4 20 1 1 196,8 Z\" fill=\"#da4453\" stroke=\"#232629\" stroke-width=\"0.7\"/>\n"
    "<rect id=\"twin\" x=\"200\" y=\"0\" width=\"10\" height=\"10\" fill=\"#da4453\"/>\n"
    "<rect id=\"twin\" x=\"212\" y=\"0\" width=\"14\" height=\"10\" fill=\"#1d99f3\"/>\n"
    "<path id=\"broken\" d=\"M 230,2 L 244,2 L 244,10 L 230,10 Z L 237 x 6\" fill=\"#f67400\"/>\n"
    "<path id=\"arcfill\" d=\"M 184,28 A 6,4 20 1 1 196,28 Z\" fill=\"#da4453\"/>\n"
    "<filter id=\"soft\" x=\"-0.2\" y=\"-0.5\" width=\"1.4\" height=\"2\"><feGaussianBlur stdDeviation=\"0.9\"/></filter>\n"
    "<rect id=\"blurred\" x=\"250\" y=\"5\" width=\"12\" height=\"3\" style=\"fill:#232629;fill-opacity:0.5;filter:url(#soft)\"/>\n"
    "<rect id=\"turned\" x=\"270\" y=\"5\" width=\"12\" height=\"3\" style=\"fill:#da4453;filter:url(#soft)\" transform=\"matrix(0,1,-1,0,282.5,-264.5)\"/>\n"
    "<g id=\"precise\" transform=\"translate(-917.46243,-480.01699)\"><rect x=\"910.4624\" y=\"473.017\" width=\"40\" height=\"40\" style=\"opacity:0.005;fill:#717171\"/><circle cx=\"930.4624\" cy=\"493.017\" r=\"17.6055\" style=\"fill:none;stroke:#70767a;stroke-opacity:0.677\"/></g>\n"
    "<g id=\"turnright\"><rect x=\"0\" y=\"60\" width=\"20\" height=\"10\" fill=\"none\"/><path d=\"M 10,65 L 14,65 L 10,65\" fill=\"none\" stroke=\"#232629\" stroke-width=\"6\" stroke-linejoin=\"round\"/></g>\n"
    "<g id=\"turnleft\"><rect x=\"30\" y=\"60\" width=\"20\" height=\"10\" fill=\"none\"/><path d=\"M 40,65 L 36,65 L 40,65\" fill=\"none\" stroke=\"#232629\" stroke-width=\"6\" stroke-linejoin=\"round\"/></g>\n"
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
