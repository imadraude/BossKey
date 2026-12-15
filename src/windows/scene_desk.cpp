#include "bosskey/windows/workspaces.hpp"
#include <algorithm>

namespace bosskey::win {
using namespace live_detail;

int LiveSceneSession::desk_row() const noexcept {
    const int pane = workspaces::lookup(scene_) ? 0 : std::clamp(active_pane_, 0, 3);
    return std::clamp(selected_row_[pane], 0, 23);
}

void LiveSceneSession::change_layout(int layout) noexcept {
    end_drag();
    desk_.layout = layout;
    desk_.panel = {-1,-1};
    desk_.menu.x = -1;
}

void LiveSceneSession::on_right_click(int px, int py) {
    if (desk_.editing) return;
    end_drag();
    const float x = static_cast<float>(px) / dpi_scale_;
    const float y = static_cast<float>(py) / dpi_scale_;
    for (auto it = zones_.rbegin(); it != zones_.rend(); ++it) {
        const auto& r = it->rect;
        if (x < r.left || y < r.top || x > r.right || y > r.bottom) continue;
        if (it->kind == HitKind::select_row) {
            active_pane_ = std::clamp(it->arg0, 0, 3);
            selected_row_[active_pane_] = std::max(0, it->arg1);
        }
        break;
    }
    desk_.menu = {x, y};
}

void LiveSceneSession::desk_action(int action) {
    desk_.menu.x = -1;
    if (action >= 0 && action < 6) {
        if(action>=2 || (action==1 && phys_w_/dpi_scale_<1230))console_open_=false;
        change_layout(action);
        return;
    }
    if (action >= 20 && action < 26) {
        auto& folded = desk_.folded[action - 20];
        folded = !folded;
        return;
    }
    switch (action) {
    case 6: desk_.expanded = !desk_.expanded; break;
    case 7:
        console_open_ = true;
        execute_interactive_command(quick_console_command());
        break;
    case 8:
        desk_.edit_row = desk_row();
        desk_.draft = desk_.notes[desk_.edit_row];
        desk_.editing = true;
        break;
    case 9:
        desk_.notes[desk_.edit_row] = desk_.draft;
        desk_.editing = false;
        if (!desk_.layout || desk_.layout == 2 || desk_.layout >= 4) change_layout(3);
        console_open_ = false;
        break;
    case 10: desk_.editing = false; break;
    case 11: console_open_ = !console_open_; break;
    case 12: paused_ = !paused_; break;
    case 13:
        if (workspaces::lookup(scene_)) {
            console_open_ = true;
            raw_typing_mode_ = true;
            cmd_input_ = L"set ";
            cmd_template_.clear();
            cmd_template_pos_ = cmd_cursor_from_end_ = 0;
        }
        break;
    case 14: execute_interactive_command(L"reset"); break;
    case 15:
        if (const auto* spec = workspaces::lookup(scene_)) execute_interactive_command(spec->commands.back());
        break;
    case 30: // Jira Kanban: advance selected ticket to next workflow column
        if (const auto* spec = workspaces::lookup(scene_)) {
            const int row = std::clamp(selected_row_[0], 0, 23);
            kanban_stage_[static_cast<std::size_t>(row)] = (kanban_stage_[static_cast<std::size_t>(row)] + 1) % 4;
            static constexpr const wchar_t* kStageNames[] = {L"OPEN", L"IN PROGRESS", L"REVIEW", L"DONE"};
            const auto stage_name = kStageNames[kanban_stage_[static_cast<std::size_t>(row)]];
            desk_.values[static_cast<std::size_t>(row)] = workspace_value(row) + 1;
            const std::wstring msg = L"OPS-" + std::to_wstring(480 + row) + L" (" + workspaces::label(*spec, row) + L") -> " + stage_name;
            push_workspace_activity(msg);
            trigger_visual_pulse(0, row, -1, kGreen, msg);
        }
        break;
    case 31: // Postman: Send live HTTP request
        if (const auto* spec = workspaces::lookup(scene_)) {
            const int row = std::clamp(selected_row_[0], 0, 23);
            ++postman_req_seq_;
            const int ms = std::max(4, workspace_value(row) + ((postman_req_seq_ % 3) - 1) * 3);
            desk_.values[static_cast<std::size_t>(row)] = ms;
            const std::wstring url = !postman_last_url_.empty() ? postman_last_url_
                : (L"/v2/" + std::wstring(spec->objects[static_cast<std::size_t>(row % 4)]) + L"/" + std::to_wstring(1001 + row));
            const std::wstring msg = L"GET " + url + L" -> 200 OK (" + std::to_wstring(ms) + L" ms)";
            push_workspace_activity(msg);
            start_live_op(L"HTTP 200 OK · " + url, kGreen, 78.0f);
            trigger_visual_pulse(0, row, -1, kGreen, L"200 OK · " + std::to_wstring(ms) + L" ms");
        }
        break;
    case 32: // Git Merge: Accept Incoming hunk & resolve conflict
        if (const auto* spec = workspaces::lookup(scene_)) {
            const int row = std::clamp(selected_row_[0], 0, 23);
            merge_resolved_[static_cast<std::size_t>(row)] = true;
            desk_.values[static_cast<std::size_t>(row)] = std::max(0, workspace_value(row) - 1);
            const std::wstring msg = L"Resolved conflict in " + workspaces::label(*spec, row) + L" (accepted incoming)";
            push_workspace_activity(msg);
            trigger_visual_pulse(0, row, -1, kGreen, msg);
        }
        break;
    case 33: // Gantt: Advance schedule bar +1d
        if (const auto* spec = workspaces::lookup(scene_)) {
            const int row = std::clamp(selected_row_[0], 0, 23);
            const int next_d = std::clamp(workspace_value(row) + 1, 1, 14);
            desk_.values[static_cast<std::size_t>(row)] = next_d;
            const std::wstring msg = workspaces::label(*spec, row) + L" duration -> " + std::to_wstring(next_d) + L"d";
            push_workspace_activity(msg);
            trigger_visual_pulse(0, row, -1, kGreen, msg);
        }
        break;
    default: break;
    }
}

void LiveSceneSession::draw_desk(const LiveDrawCtx& c, const LiveDrawCtx& full, float terminal) {
    const auto* spec = workspaces::lookup(scene_);
    const auto& p = *c.pal;
    const auto& profile = console_profile();
    const float W = c.width, H = c.height;
    const auto action = HitKind::panel_action;
    auto panel = [&](float x, float y, float w, float h) {
        c.fill_rect(x+3,y+4,w,h,0x000000,.35f);
        c.fill_rect(x,y,w,h,p.bg_panel);
        c.draw_rect(x,y,w,h,p.border_dim);
        c.add_hit(x,y,w,h,HitKind::none);
    };
    const bool explorer = desk_.layout == 1 || desk_.layout == 3;
    if (desk_.layout != 0 && (!console_open_ || (explorer && W>=1230))) {
        const bool right = (desk_.layout == 1 || desk_.layout == 4 || (console_open_ && explorer)) && W >= 1230;
        const bool bottom = desk_.layout == 2 && H >= 700;
        const bool log = desk_.layout == 2 || desk_.layout >= 4;
        const bool compact_dock = !right && (desk_.layout == 1 || desk_.layout == 4);
        const float w = right ? std::min(330.f,W*.225f) : bottom ? W : std::min(W-12,log?510.f:322.f);
        const float h = right ? H : bottom ? std::min(210.f,H*.22f) : std::min(H-12,log?248.f:324.f);
        const float x = right ? W-w : bottom ? 0.f :
            std::clamp(desk_.panel.x < 0 ? (compact_dock ? 8.f : W-w-28) : desk_.panel.x, 0.f, W-w);
        const float y = right ? 0.f : bottom ? H-h :
            std::clamp(desk_.panel.y < 0 ? (log ? H-h-48 : 96.f) : desk_.panel.y,0.f,H-h);
        panel(x,y,w,h);
        c.fill_rect(x,y,w,29,p.bg_header);
        c.text(log ? L"OUTPUT" : L"EXPLORER",c.mono_bold,x+10,y,w-90,29,p.accent_primary);
        if (!bottom && !right) c.add_hit(x,y,w-78,29,HitKind::drag_panel);
        c.action_btn(x+w-74,y+5,42,19,right||bottom||compact_dock?L"Float":L"Dock",p.accent_primary,action,
                     right||bottom||compact_dock?(log?5:3):(log?4:1));
        c.action_btn(x+w-27,y+5,22,19,L"×",kTextMuted,action,0);
        c.text(profile.title,c.ui_bold,x+10,y+32,w-20,24,kTextBright);
        const float limit = y+h-36;
        float line = y+60;
        if (!log) {
            const int row = desk_row();
            const std::wstring caption = spec ? workspaces::label(*spec,row)
                                              : std::wstring(env().cluster)+L" / "+profile.host_role;
            const bool exp_hov = c.hovered(x+6,line,w-12,24);
            c.fill_rect(x+6,line,w-12,24,exp_hov ? p.bg_header_active : p.bg_row_sel);
            c.text((desk_.expanded?L"▾  ":L"▸  ")+caption,c.ui_bold,x+13,line,w-24,24,kTextBright);
            c.add_hit(x+6,line,w-12,24,action,6);
            line += 29;
            if (desk_.expanded) {
                auto field = [&](std::wstring_view key, std::wstring_view value) {
                    c.text(key,c.ui_sm,x+21,line,82,21,kTextMuted);
                    c.text(value,c.mono_sm,x+105,line,w-116,21,kTextNormal);
                    line += 22;
                };
                field(L"Cluster",env().cluster);
                field(L"Region",env().region);
                if (spec) {
                    field(L"View",spec->tabs[active_tab_]);
                    field(spec->metric,std::to_wstring(workspace_value(row)));
                } else field(L"Host",env().fqdn);
                field(L"State",paused_?L"Paused":L"Connected");
                if (c.hovered(x+12,line,w-22,22)) c.fill_rect(x+12,line,w-22,22,p.bg_header_active);
                field(L"Note",desk_.notes[row].empty()?L"Add note…":desk_.notes[row]);
                c.add_hit(x+12,line-22,w-22,22,action,8);
            }
            if (spec) {
                c.action_btn(x+12,line+4,88,20,L"Set value",p.accent_primary,action,13);
                c.action_btn(x+106,line+4,72,20,L"Reset",kTextNormal,action,14);
                line += 32;
            }
            if (limit-line > 100) {
                c.text(L"ACTIVITY",c.mono_bold,x+12,line,w-24,26,kTextMuted);
                line += 28;
            }
        }
        const int count = std::min(static_cast<int>(console_lines_.size()),
                                   std::max(0,static_cast<int>((limit-line)/17)));
        for (int i=count;i>0;--i) {
            const auto& item=console_lines_[console_lines_.size()-i];
            c.text(item.text,c.mono_xs,x+12,line,w-24,17,item.color);
            line += 17;
        }
        c.action_btn(x+9,limit+5,79,21,profile.quick_label,p.accent_primary,action,7);
        c.action_btn(x+94,limit+5,76,21,L"Terminal",kTextNormal,action,11);
        c.action_btn(x+176,limit+5,64,21,L"Note",kTextNormal,action,8);
    }
    if (console_open_) draw_terminal(full, terminal);
    if (desk_.menu.x >= 0) {
        const float w=std::min(W,224.f), h=spec?272.f:228.f;
        const float x=std::min(W-w,desk_.menu.x), y=std::max(0.f,std::min(H-h,desk_.menu.y));
        c.add_hit(0,0,W,H,action,-1);
        panel(x,y,w,h);
        const wchar_t* items[]={L"Focus",L"Explorer  /  right",L"Output  /  bottom",L"Floating explorer",
            L"Output  /  right",L"Floating output",profile.quick_label,L"Edit note             F8",
            L"Terminal",paused_?L"Resume":L"Pause",L"Set value…",L"Reset value"};
        constexpr int ids[]={0,1,2,3,4,5,7,8,11,12,13,14};
        for(int i=0;i<(spec?12:10);++i) {
            const float top=y+4+22.f*static_cast<float>(i);
            if(c.mouse_x>=x && c.mouse_x<x+w && c.mouse_y>=top && c.mouse_y<top+22)
                c.fill_rect(x+3,top,w-6,22,p.bg_row_sel);
            if(i==desk_.layout)c.circle(x+11,top+11,3,p.accent_primary);
            c.text(items[i],c.ui_sm,x+21,top,w-25,22,kTextBright);
            c.add_hit(x,top,w,22,action,ids[i]);
        }
    }
    if (desk_.editing) {
        const float w=std::min(480.f,W-16), x=(W-w)/2, y=std::max(0.f,(H-128)/2);
        c.add_hit(0,0,W,H,HitKind::none);
        panel(x,y,w,128);
        c.text(L"Edit note   /   "+std::wstring(profile.title),c.ui_bold,x+12,y+6,w-24,26,kTextBright);
        c.fill_rect(x+12,y+40,w-24,32,p.bg_void);
        const auto n=static_cast<std::size_t>(std::max(1.f,(w-50)/8));
        c.text(desk_.draft.substr(desk_.draft.size()>n?desk_.draft.size()-n:0)+L"▏",
               c.mono_sm,x+18,y+40,w-36,32,kTextBright);
        c.action_btn(x+w-180,y+87,80,24,L"Cancel",kTextMuted,action,10);
        c.action_btn(x+w-92,y+87,80,24,L"Save",p.accent_primary,action,9);
    }
}
} // namespace bosskey::win
