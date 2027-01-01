/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The large window: picking a source and editing on a timeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "app.h"

namespace Capture
{

struct SourceTile
{
    Target What;
    wchar_t Name[96], Title[96];
};

class Lens
{
public:
    Lens();
    ~Lens();
    void Start(HWND notify, UINT message);
    void Stop();
    void Set(const std::vector<SourceTile> &tiles, int chosen, int width, int height);
    bool Tile(Canvas &canvas, size_t index, const Box &box);
    bool Preview(Canvas &canvas, const Box &box);

private:
    static DWORD WINAPI Thread(void *context);
    void Run();
    bool Take(const Target &target, int width, int height, Bitmap &out);

    HWND m_Notify;
    UINT m_Message;
    HANDLE m_Thread, m_Wake;
    CRITICAL_SECTION m_Lock;
    volatile LONG m_Quit;
    std::vector<Target> m_Targets;
    std::vector<Bitmap *> m_Pictures;
    Bitmap m_Preview, m_Whole;
    int m_Chosen, m_Width, m_Height, m_Generation;
};

class Studio : public Window
{
public:
    Studio();
    bool Open();
    bool OpenFile(const wchar_t *path);

protected:
    void Draw(UI &ui);
    void Act(int action, int index);
    bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);

    void SetEditing(bool editing);
    void LoadSources();
    void DrawCapture(UI &ui);
    void DrawSources(UI &ui, const Box &box);

    void DrawEditor(UI &ui);
    void DrawTop(UI &ui, const Box &box);
    void DrawTools(UI &ui, const Box &box);
    void DrawTransport(UI &ui, const Box &box);
    void DrawActions(UI &ui, const Box &box);
    void DrawTimeline(UI &ui, const Box &box);
    void DrawClips(UI &ui, const Box &row, int kind);
    int Lanes(int kind, std::vector<int> *lanes) const;
    void DragVoice(Item &item, int x);
    void DrawBlocks(UI &ui, const Box &row, int kind);
    void DrawPanel(UI &ui, const Box &box);
    void DrawItemPanel(UI &ui, Box row, Item &item);
    void DrawCropPanel(UI &ui, Box row);
    int Rows(UI &ui, int *heights) const;
    void Head(UI &ui, Box *row, const wchar_t *title, const wchar_t *shown);
    void Part(UI &ui, Box *row);
    bool Check(UI &ui, int id, Box *row, int name, bool *value);
    void PickRow(UI &ui, Box *row, int name, const wchar_t *shown, int what);
    bool Slide(UI &ui, int id, Box *row, int name, const wchar_t *shown, float value, float *changed);
    bool Swatches(UI &ui, Box *row, uint32_t *color);
    void Keys(UI &ui);

    void SplitHere();
    void DeleteSelected();
    void Duplicate();
    void Freeze();
    void Jump(int by);
    void RemoveSilence();
    void SpeedMenu();
    void Pick(int what);
    void ToggleVoice();
    void PumpVoice(bool last);
    void ExportAs();
    void ChooseFile();
    int XOf(double frame) const;
    double FrameAt(int x) const;

    bool m_Editing;
    std::vector<SourceTile> m_Tiles;
    int m_Chosen, m_TileScroll, m_Ticks;
    Lens m_Lens;
    Meters m_Meters;
    HWND m_Picked;

    Document m_Document;
    Stage m_Stage;
    bool m_Sliding;
    float m_Zoom;
    double m_Scroll, m_PerFrame;
    Box m_Lane;
    int m_DragItem, m_DragPart, m_DragFrom, m_DragStart, m_DragEnd, m_DragClip;
    float m_DragSkip;
    SoundInput m_Mic;
    std::vector<short> m_Take;
    LONGLONG m_TakeOrigin;
    int m_TakeStart;
    bool m_Taking;
};

}
