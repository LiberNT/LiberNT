/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The windows of the program and what they share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "render.h"
#include "resource.h"
#include "ui.h"

namespace Capture
{

enum
{
    WM_PLAYER = WM_APP + 1,
    WM_THUMBS,
    WM_EXPORTED,
    WM_RECORDED,
    WM_SHELF
};

enum class Tool
{
    Select,
    Cut,
    Crop,
    Zoom,
    Text,
    Arrow,
    Blur,
    Speed,
    Voice
};

class Document
{
public:
    explicit Document(bool skipGaps);
    ~Document() { Close(); }

    bool Open(const wchar_t *path, HWND window);
    void Close();
    bool IsOpen() const { return Film.Frames > 0; }
    void Show(int width, int height, bool whole);
    void Go(int frame);
    void Step(int by);
    void SetSpeed(float speed);
    void Play();
    void Played();
    bool Export(const wchar_t *path, bool still = false);
    bool SaveBeside();
    void CopyFrame();
    void Copy();
    void Exported();
    int Source() const { return Edit.At(Position).Source; }
    int CurrentClip() const { return Edit.At(Position).Clip; }
    int LengthFrames() const { return Edit.Length(); }

    Capture::Film Film;
    Capture::Edit Edit;
    VoiceList Voices;
    Capture::Player Player;
    Capture::Thumbs Thumbs;
    Capture::Exporter Exporter;
    int Position;
    wchar_t Saved[MAX_PATH];

private:
    Capture::Edit Closed() const;
    int ToClosed(int frame) const;
    int FromClosed(int frame) const;
    bool StorePath(wchar_t *path) const;
    void Keep();
    void Recall();

    HWND m_Window;
    bool m_Skip, m_CopyAfter;
    Capture::Edit m_View;
    int m_ViewVersion, m_ShownVersion, m_ShownFrame, m_ShownWidth, m_ShownHeight;
    bool m_ViewWhole;
};

class Stage
{
public:
    Stage();
    void Draw(UI &ui, const Box &box, Document &document);
    void Reset();
    void Delete(Document &document);
    bool Typing(const Document &document) const;

    Capture::Tool Tool;
    Figure Form;
    int Selected;

private:
    void DrawCrop(UI &ui, Document &document);
    void DrawItems(UI &ui, Document &document);
    void Handle(UI &ui, float x, float y);
    int Grip(UI &ui, const float *corners, bool arrow) const;

    Box m_Place;
    float m_View[4], m_Start[4], m_FromX, m_FromY;
    int m_Grip;
};

struct ShelfItem
{
    wchar_t Path[MAX_PATH];
    Bitmap Picture;
    int Seconds;
};

class Shelf
{
public:
    static const int Count = 3;

    Shelf();
    ~Shelf();
    void Load(HWND notify, UINT message);
    void Take();

    ShelfItem Items[Count];

private:
    static DWORD WINAPI Thread(void *context);
    HANDLE m_Thread;
    HWND m_Notify;
    UINT m_Message;
    wchar_t m_Folder[MAX_PATH];
    ShelfItem m_Next[Count];
};

class Meters
{
public:
    Meters() : m_Open(false) { Levels[0] = Levels[1] = 0; }
    void Update(bool wanted);
    float Levels[2];

private:
    SoundInput m_Inputs[2];
    bool m_Open, m_Tried[2];
};

void FormatTime(wchar_t *text, size_t size, double seconds, bool tenths);
void DrawHatch(UI &ui, const Box &box);
bool DrawSaved(UI &ui, const Document &document, int center, int bottom);
void DrawProgress(UI &ui, Document &document, const Box &box);

enum class Asked
{
    Nothing,
    Quality,
    Begin
};

bool DrawMode(UI &ui, const Box &row);
bool DrawSource(UI &ui, int id, const Box &box, Source &from);
Asked DrawRecorder(UI &ui, Box *row, const Meters &meters, bool enabled);
void DrawStrip(UI &ui, const Box &box, Document &document, int from, int to, int tile);
std::vector<uint8_t> WaveOf(const std::vector<short> &voice);
void DrawWave(UI &ui, const Box &box, const std::vector<uint8_t> &peaks, int count, double from, double to, Pixel color);
void CopyPicture(HWND window, const Bitmap &picture);
void CopyFileName(HWND window, const wchar_t *path);

class Flyout;
class Chip;
class Ring;
class Pen;
class Picker;
class Countdown;
class Viewer;
class Studio;

class App
{
public:
    App();
    ~App();

    int Run(const wchar_t *command);
    void Command(const wchar_t *command);
    void Begin(bool video, const Target *target, bool studio);
    void Picked(const Target &target, const Bitmap *frozen);
    void Cancelled();
    void Go();
    void StopRecording();
    void TogglePen();
    bool PenDown() const { return m_Pen != NULL; }
    void OpenFilm(const wchar_t *path, bool studio);
    void OpenStudio();
    void Closed(Window *window);
    void OpenFolder();
    void Menu(HWND window, const Box &place, bool quality);
    const Target &Current() const { return m_Target; }

    Capture::Recorder Recorder;
    HWND Host;

private:
    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void Shoot(const Bitmap *frozen);
    void Recorded();
    bool Busy() const;

    Flyout *m_Flyout;
    Chip *m_Chip;
    Ring *m_Ring;
    Pen *m_Pen;
    Picker *m_Picker;
    Countdown *m_Countdown;
    std::vector<Viewer *> m_Viewers;
    Studio *m_Studio;
    std::vector<Window *> m_Dead;
    Target m_Target;
    bool m_Video, m_ForStudio;
};

extern App *Program;

class Flyout : public Window
{
public:
    bool Open();

private:
    void Draw(UI &ui);
    void Act(int action, int index);
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);
    RECT Place(float scale) const;
    Shelf m_Shelf;
    Meters m_Meters;
    bool m_Menu;
};

class Chip : public Window
{
public:
    bool Open();
    void Arrange();

private:
    void Draw(UI &ui);
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);
};

class Ring : public Window
{
public:
    bool Open(const Target &target);
    void Arrange();

private:
    void Draw(UI &ui);
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);
    Target m_Target;
    RECT m_Around;
};

class Pen : public Window
{
public:
    bool Open(const RECT &area);

private:
    void Draw(UI &) {}
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);
    void Present();
    Bitmap m_Ink;
    Canvas m_Canvas;
    POINT m_Last;
    bool m_Down;
    int m_Color;
};

class Countdown : public Window
{
public:
    bool Open(const RECT &area, int seconds);

private:
    void Draw(UI &ui);
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);
    int m_Left;
};

class Picker : public Window
{
public:
    bool Open(Source from, bool video);

private:
    void Draw(UI &ui);
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);
    void Finish(const RECT &region, HWND window);
    void Act(int action, int index);
    Bitmap m_Frozen, m_Dim;
    Target m_Target;
    std::vector<TopWindow> m_Windows;
    RECT m_Screen;
    POINT m_From;
    Source m_Source;
    bool m_Video, m_Dragging, m_Done;
};

class Viewer : public Window
{
public:
    Viewer();
    bool Open(const wchar_t *path);

private:
    void Draw(UI &ui);
    void Act(int action, int index);
    void DrawFilm(UI &ui, const Box &all);
    void DrawPhoto(UI &ui, const Box &all);
    void DrawSave(UI &ui, int right, const Box &row);
    void Keys(UI &ui);
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);
    Document m_Document;
    Stage m_Stage;
    int m_StepSize;
};

}
