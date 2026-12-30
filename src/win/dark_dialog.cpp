#include "win/dark_dialog.hpp"

#include <commctrl.h>

#include <algorithm>
#include <iterator>

namespace tt::win {

namespace detail {

LRESULT CALLBACK darkDialogButtonSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR subclass_id,
    DWORD_PTR ref_data)
{
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkDialogButtonSubclassProc, subclass_id);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (msg == WM_ERASEBKGND)
    return 1;
  if (msg == WM_PAINT)
  {
    int const dpi = static_cast<int>(ref_data > 0 ? ref_data : 96);
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);

    HBRUSH bg_br = CreateSolidBrush(RGB(32, 32, 32));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    HFONT font = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
    HGDIOBJ old_font = font ? SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);

    LONG_PTR const style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    LONG_PTR const type = style & BS_TYPEMASK;
    bool const enabled = (IsWindowEnabled(hwnd) != FALSE);
    wchar_t text[128]{};
    GetWindowTextW(hwnd, text, static_cast<int>(std::size(text)));
    SetTextColor(hdc, enabled ? RGB(236, 236, 236) : RGB(130, 130, 130));

    if (type == BS_GROUPBOX)
    {
      TEXTMETRICW tm{};
      GetTextMetricsW(hdc, &tm);
      int const top_y = std::max(4, static_cast<int>(tm.tmHeight / 2));
      HPEN pen = CreatePen(PS_SOLID, 1, RGB(78, 78, 78));
      HGDIOBJ old_pen = SelectObject(hdc, pen);
      HGDIOBJ old_br = SelectObject(hdc, GetStockObject(NULL_BRUSH));
      Rectangle(hdc, rc.left, rc.top + top_y, rc.right, rc.bottom);
      SelectObject(hdc, old_br);
      SelectObject(hdc, old_pen);
      DeleteObject(pen);

      if (text[0] != L'\0')
      {
        SIZE tsz{};
        GetTextExtentPoint32W(hdc, text, static_cast<int>(wcslen(text)), &tsz);
        int const pad = MulDiv(4, dpi, 96);
        RECT trc{rc.left + MulDiv(8, dpi, 96), rc.top, rc.left + MulDiv(8, dpi, 96) + tsz.cx + pad * 2, rc.top + tm.tmHeight + 2};
        HBRUSH clear_br = CreateSolidBrush(RGB(32, 32, 32));
        FillRect(hdc, &trc, clear_br);
        DeleteObject(clear_br);
        trc.left += pad;
        DrawTextW(hdc, text, -1, &trc, DT_LEFT | DT_TOP | DT_SINGLELINE);
      }
    }
    else
    {
      bool const checked = (SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
      int const box_sz = MulDiv(13, dpi, 96);
      int const cy = (rc.top + rc.bottom) / 2;
      RECT box_rc{rc.left, cy - box_sz / 2, rc.left + box_sz, cy - box_sz / 2 + box_sz};

      COLORREF const fill_c = checked ? RGB(0, 120, 212) : RGB(42, 42, 42);
      COLORREF const border_c = checked ? RGB(0, 120, 212) : (enabled ? RGB(155, 155, 155) : RGB(95, 95, 95));
      HBRUSH fbr = CreateSolidBrush(fill_c);
      HPEN bpen = CreatePen(PS_SOLID, 1, border_c);
      HGDIOBJ old_br = SelectObject(hdc, fbr);
      HGDIOBJ old_pen = SelectObject(hdc, bpen);

      if (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON)
      {
        if (checked)
        {
          HBRUSH inner_br = CreateSolidBrush(RGB(42, 42, 42));
          SelectObject(hdc, inner_br);
          Ellipse(hdc, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom);
          SelectObject(hdc, fbr);
          int const inset = std::max(3, box_sz / 4);
          Ellipse(hdc, box_rc.left + inset, box_rc.top + inset, box_rc.right - inset, box_rc.bottom - inset);
          DeleteObject(inner_br);
        }
        else
        {
          Ellipse(hdc, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom);
        }
      }
      else
      {
        Rectangle(hdc, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom);
        if (checked)
        {
          HPEN cpen = CreatePen(PS_SOLID, std::max(1, MulDiv(2, dpi, 96)), RGB(255, 255, 255));
          SelectObject(hdc, cpen);
          int const cx = box_rc.left + box_sz / 2;
          MoveToEx(hdc, box_rc.left + box_sz / 4, cy, nullptr);
          LineTo(hdc, cx - 1, box_rc.bottom - box_sz / 4);
          LineTo(hdc, box_rc.right - box_sz / 5, box_rc.top + box_sz / 4);
          SelectObject(hdc, bpen);
          DeleteObject(cpen);
        }
      }

      SelectObject(hdc, old_br);
      SelectObject(hdc, old_pen);
      DeleteObject(fbr);
      DeleteObject(bpen);

      if (text[0] != L'\0')
      {
        int const gap = MulDiv(5, dpi, 96);
        RECT trc{box_rc.right + gap, rc.top, rc.right, rc.bottom};
        DrawTextW(hdc, text, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      }
    }

    if (old_font)
      SelectObject(hdc, old_font);
    EndPaint(hwnd, &ps);
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

} // namespace detail

DarkDialogTheme::~DarkDialogTheme()
{
  cleanup();
}

void DarkDialogTheme::init(bool dark_mode)
{
  cleanup();
  enabled = dark_mode;
  if (enabled)
  {
    bg_brush = CreateSolidBrush(RGB(32, 32, 32));
    edit_brush = CreateSolidBrush(RGB(43, 43, 43));
  }
}

void DarkDialogTheme::cleanup()
{
  if (bg_brush)
  {
    DeleteObject(bg_brush);
    bg_brush = nullptr;
  }
  if (edit_brush)
  {
    DeleteObject(edit_brush);
    edit_brush = nullptr;
  }
  enabled = false;
}

void drawDarkOwnerButton(DRAWITEMSTRUCT const& dis, UINT default_btn_id)
{
  bool const disabled = (dis.itemState & ODS_DISABLED) != 0;
  bool const pressed = (dis.itemState & ODS_SELECTED) != 0;
  bool const focused = (dis.itemState & ODS_FOCUS) != 0;
  COLORREF const fill = disabled ? RGB(42, 42, 42) : (pressed ? RGB(74, 74, 74) : RGB(52, 52, 52));
  COLORREF const border = (!disabled && (dis.CtlID == default_btn_id || focused))
                              ? RGB(130, 165, 220)
                              : RGB(105, 105, 105);

  HBRUSH br = CreateSolidBrush(fill);
  FillRect(dis.hDC, &dis.rcItem, br);
  DeleteObject(br);

  HPEN pen = CreatePen(PS_SOLID, 1, border);
  HPEN old_pen = static_cast<HPEN>(SelectObject(dis.hDC, pen));
  HBRUSH old_br = static_cast<HBRUSH>(SelectObject(dis.hDC, GetStockObject(NULL_BRUSH)));
  Rectangle(dis.hDC, dis.rcItem.left, dis.rcItem.top, dis.rcItem.right, dis.rcItem.bottom);
  SelectObject(dis.hDC, old_br);
  SelectObject(dis.hDC, old_pen);
  DeleteObject(pen);

  wchar_t txt[128]{};
  GetWindowTextW(dis.hwndItem, txt, static_cast<int>(std::size(txt)));
  SetBkMode(dis.hDC, TRANSPARENT);
  SetTextColor(dis.hDC, disabled ? RGB(135, 135, 135) : RGB(240, 240, 240));
  RECT trc = dis.rcItem;
  DrawTextW(dis.hDC, txt, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

bool handleDarkDialogMessage(
    DarkDialogTheme const& theme,
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    LRESULT& out_result,
    UINT default_btn_id)
{
  if (!theme.enabled)
    return false;

  switch (msg)
  {
    case WM_ERASEBKGND:
      if (theme.bg_brush)
      {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(reinterpret_cast<HDC>(wparam), &rc, theme.bg_brush);
        out_result = 1;
        return true;
      }
      return false;

    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
      if (theme.bg_brush)
      {
        HDC hdc = reinterpret_cast<HDC>(wparam);
        SetTextColor(hdc, RGB(240, 240, 240));
        SetBkColor(hdc, RGB(32, 32, 32));
        out_result = reinterpret_cast<LRESULT>(theme.bg_brush);
        return true;
      }
      return false;

    case WM_CTLCOLOREDIT:
      if (theme.edit_brush)
      {
        HDC hdc = reinterpret_cast<HDC>(wparam);
        SetTextColor(hdc, RGB(240, 240, 240));
        SetBkColor(hdc, RGB(43, 43, 43));
        out_result = reinterpret_cast<LRESULT>(theme.edit_brush);
        return true;
      }
      return false;

    case WM_DRAWITEM:
    {
      auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
      if (dis && dis->CtlType == ODT_BUTTON)
      {
        drawDarkOwnerButton(*dis, default_btn_id);
        out_result = TRUE;
        return true;
      }
      return false;
    }

    default:
      return false;
  }
}

void applyDarkDialogControls(HWND dlg, DarkDialogTheme const& theme, int dpi)
{
  if (!theme.enabled || !dlg)
    return;
  for (HWND child = GetWindow(dlg, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
  {
    wchar_t cls[32]{};
    GetClassNameW(child, cls, static_cast<int>(std::size(cls)));
    if (_wcsicmp(cls, L"Button") == 0)
    {
      LONG_PTR const type = GetWindowLongPtrW(child, GWL_STYLE) & BS_TYPEMASK;
      if (type == BS_AUTOCHECKBOX || type == BS_CHECKBOX ||
          type == BS_AUTORADIOBUTTON || type == BS_RADIOBUTTON ||
          type == BS_GROUPBOX)
      {
        SetWindowSubclass(child, detail::darkDialogButtonSubclassProc, 1, static_cast<DWORD_PTR>(dpi > 0 ? dpi : 96));
      }
    }
  }
}

} // namespace tt::win
