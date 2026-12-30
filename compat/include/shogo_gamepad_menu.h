// Options > gamepad: the right stick, and what each button does.
#pragma once
#include "BaseMenu.h"
#include <vector>

// Adds the actions the game's configs don't have and, for a player who has no
// gamepad buttons bound yet, binds the usual ones. Once the config is read.
void SetUpGamepad(CClientDE *client);

class CGamepadMenu : public CBaseMenu {
public:
    DBOOL LoadAllSurfaces() override { return LoadSurfaces(); }
    void UnloadAllSurfaces() override { UnloadSurfaces(); }
    void HandleInput(int key) override;  // Delete (X on the pad) clears a binding
    void Up() override { move(-1, true); }
    void Down() override { move(1, true); }
    void PageUp() override { move(-10, false); }
    void PageDown() override { move(10, false); }
    void Home() override { move(-1000, false); }
    void End() override { move(1000, false); }
    void Right() override { change(1); }
    void Left() override { change(-1); }
    void Return() override;
    void Esc() override;
    void Draw(HSURFACE screen, int width, int height, int textOffset = 0) override;

private:
    struct Row {
        HSURFACE name[2] = {}, value[2] = {};  // plain, selected
        int height = 0;
    };
    std::vector<Row> rows;
    HSURFACE hint = DNULL;
    bool waiting = false;  // for a button to bind to the selected action
    float pause = 0;       // seconds until the menu takes input again

    void move(int by, bool wrap);
    void change(int delta);
    void bind(const char *button);
    void reload();
    bool small() const { return m_szScreen.cx < 640 || m_szScreen.cy < 400; }  // the key bindings menu's letters
    int secondColumn() const { return small() ? 120 : 260; }
    int listTop() { return m_nMenuY + int(m_szMenuTitle.cy) + m_nMenuTitleSpacing; }
    int shownFrom(int top);  // the last row that fits below row `top`
    void keepSelectionShown();
    DBOOL LoadSurfaces() override;
    void UnloadSurfaces() override;
    void PostCalculateMenuDims() override;
};
