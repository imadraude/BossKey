#include "bosskey/windows/workspaces.hpp"
#include <cmath>
#include <cerrno>
#include <cwchar>
#include <cwctype>

namespace bosskey::win {
namespace {
using workspaces::Layout;
using workspaces::Spec;
using Kind = boss_key::LiveSceneKind;
using Color = std::uint32_t;
using std::to_wstring;

using workspaces::label;

// Stable per-object variation; independent of the current tab and paint rate.
unsigned mix(unsigned n) {
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    return n ^ (n >> 16);
}
bool matches(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
}
}

int LiveSceneSession::workspace_value(int index) const {
    return workspace_sample(index,0);
}

int LiveSceneSession::workspace_sample(int index,int age) const {
    const auto* spec=workspaces::lookup(scene_);
    if (!spec || index<0 || index>=24) return 0;
    if (desk_.values[index]) return *desk_.values[index];
    const unsigned key=mix(static_cast<unsigned>(scene_)*4099u+env_idx_*37u+index);
    const int seed=static_cast<int>(key%100003u);
    const int tick=(spec->hz ? workspace_frame_ : 0)-age*5;
    const auto noise=[&](int period,int range){
        return static_cast<int>(mix(key+static_cast<unsigned>((tick+86400)/period))%range);
    };
    const int jitter=noise(1,5)+noise(5,7);
    const int base=seed%76+6;
    switch(scene_) {
    case Kind::imports: return seed%947;
    case Kind::excel: case Kind::assets: {
        constexpr int prices[]={900,3800,240,620};
        constexpr int devices[]={990,240,130,420};
        return (scene_==Kind::excel?prices:devices)[index%4]+seed%180;
    }
    case Kind::hyperv: return (2048 << (seed%4)) + (noise(1, 7) - 3) * 16;
    case Kind::events: {
        constexpr int ids[]={219,7036,98,7001};
        return ids[(index + noise(2, 4)) % 4];
    }
    case Kind::iops: return 240+seed%3600+noise(1,215)+noise(6,510);
    case Kind::latency: return 4+(index%4)*13+noise(1,5)+noise(5,3)+(noise(1,37)==0?17:0);
    case Kind::spectrum: return -37-seed%32-noise(1,9);
    case Kind::snapshots: return 8+seed%30;
    case Kind::uptime: return 3400+seed%7000+tick/2;
    case Kind::jobs: return 5+seed%186;
    case Kind::veeam: return (seed+(tick+86400))%101;
    case Kind::bms: return 19+seed%5+noise(3,3);
    case Kind::gantt: return 2+seed%12;
    case Kind::floor: return 4+2*(seed%22);
    case Kind::leases: return 7+seed%224;
    case Kind::drawio: return 1+seed%6;
    case Kind::server: return seed%30+noise(2,7);
    case Kind::gitlab: return 14+seed%315+noise(2,9);
    case Kind::sip: return 3+seed%67+noise(1,6);
    case Kind::prtg: return 4+seed%56+noise(1,11);
    case Kind::rdp: return 12+seed%30+noise(1,9);
    case Kind::sql: case Kind::dbeaver: case Kind::inventory: case Kind::etl:
        return 128+seed%79800;
    case Kind::vscode: case Kind::idea: return 32+seed%370;
    case Kind::merge: return 1+seed%7;
    case Kind::queues: return noise(1,14)+noise(4,24);
    case Kind::ad: return 4+seed%250;
    case Kind::policy: return 1+seed%8;
    case Kind::winbox: case Kind::matrix: return 45+seed%690+noise(2,110)+noise(1,52);
    case Kind::powerbi: return 1100+seed%70000;
    case Kind::jira: return 1+seed%38;
    case Kind::equipment: return std::clamp(18+seed%79-noise(6,3), 5, 100);
    default: return base+(spec->hz?jitter:0);
    }
}

void LiveSceneSession::workspace_command(std::wstring_view command) {
    const auto& s = *workspaces::lookup(scene_);
    auto& row = selected_row_[0];
    if (matches(command,L"help") || command == L"?") {
        for (auto item : s.commands) push_console_line(item);
        push_console_line(L"set <n> / add <n> / reset / filter <txt> / sort <desc|asc|name> / note <txt>");
        push_console_line(L"run / tab <1..4> / next / prev / theme / dc / layout <0..5> / pause / clear");
        return;
    }
    const bool is_run_alias = matches(command,L"run") || matches(command,L"refresh") || matches(command,L"sync") ||
                              matches(command,L"scan") || matches(command,L"apply") || matches(command,L"exec");
    if (matches(command,L"filter") || matches(command.substr(0,7),L"filter ") || matches(command.substr(0,5),L"grep ")) {
        const auto arg = command.size() > 7 && matches(command.substr(0,7),L"filter ") ? command.substr(7)
                       : (command.size() > 5 && matches(command.substr(0,5),L"grep ") ? command.substr(5) : std::wstring_view{});
        if (arg.empty() || matches(arg,L"clear") || matches(arg,L"off") || matches(arg,L"reset")) {
            active_filter_.clear();
            push_console_line(L"Filter cleared (24 objects visible)",live_detail::kGreen);
            trigger_visual_pulse(0, row, -1, live_detail::kGreen, L"Filter cleared");
        } else {
            active_filter_ = std::wstring(arg);
            // Jump to first matching object so the screen visibly reacts immediately.
            std::wstring al = active_filter_;
            for (wchar_t& ch : al) ch = static_cast<wchar_t>(std::towlower(ch));
            for (int i = 0; i < 24; ++i) {
                std::wstring nm = label(s, i);
                for (wchar_t& ch : nm) ch = static_cast<wchar_t>(std::towlower(ch));
                if (nm.find(al) != std::wstring::npos) { row = i; break; }
            }
            push_console_line(L"Applied filter: \"" + active_filter_ + L"\"",live_detail::kGreen);
            trigger_visual_pulse(0, row, -1, s.profile.accent, L"Filter: " + active_filter_);
        }
        return;
    }
    if (matches(command,L"sort") || matches(command.substr(0,5),L"sort ")) {
        const auto arg = command.size() > 5 ? command.substr(5) : std::wstring_view{};
        if (matches(arg,L"asc")) workspace_sort_mode_ = 2;
        else if (matches(arg,L"desc") || matches(arg,L"value")) workspace_sort_mode_ = 1;
        else if (matches(arg,L"name")) workspace_sort_mode_ = 3;
        else if (matches(arg,L"default") || matches(arg,L"reset")) workspace_sort_mode_ = 0;
        else workspace_sort_mode_ = (workspace_sort_mode_ + 1) % 4;
        static constexpr const wchar_t* kSortLbl[] = {L"default", L"value desc", L"value asc", L"name"};
        push_console_line(L"Sorted by " + std::wstring(kSortLbl[workspace_sort_mode_]),live_detail::kSky);
        trigger_visual_pulse(0, row, -1, s.profile.accent, L"Sort: " + std::wstring(kSortLbl[workspace_sort_mode_]));
        return;
    }
    if (matches(command.substr(0,5),L"note ")) {
        desk_.notes[static_cast<std::size_t>(row)] = std::wstring(command.substr(5));
        push_console_line(label(s,row) + L"  note updated",live_detail::kGreen);
        trigger_visual_pulse(0, row, -1, live_detail::kGreen, L"Note saved on " + label(s,row));
        return;
    }
    if (matches(command.substr(0,4),L"tab ")) {
        const auto arg = command.substr(4);
        int t = _wtoi(std::wstring(arg).c_str());
        if (t >= 1 && t <= 4) active_tab_ = t - 1;
        else {
            for (int i = 0; i < 4; ++i) if (matches(arg, s.tabs[i])) active_tab_ = i;
        }
        push_console_line(std::wstring(s.name) + L"  /  " + s.tabs[active_tab_], live_detail::kSky);
        trigger_visual_pulse(0, row, -1, s.profile.accent, L"View: " + std::wstring(s.tabs[active_tab_]));
        return;
    }
    if (matches(command,L"theme") || matches(command.substr(0,6),L"theme ")) {
        palette_idx_ = (palette_idx_ + 1) % live_detail::kPaletteCount;
        brushes_.clear();
        push_console_line(L"Palette -> " + std::wstring(live_detail::get_palette(palette_idx_).name),live_detail::kSky);
        return;
    }
    if (matches(command,L"dc") || matches(command.substr(0,3),L"dc ")) {
        env_idx_ = (env_idx_ + 1) % live_detail::kEnvProfileCount;
        push_console_line(L"Cluster -> " + std::wstring(env().cluster) + L" (" + env().region + L")",live_detail::kSky);
        trigger_visual_pulse(0, row, -1, s.profile.accent, std::wstring(env().cluster));
        return;
    }
    if (matches(command.substr(0,7),L"layout ")) {
        const int lay = std::clamp(_wtoi(std::wstring(command.substr(7)).c_str()), 0, 5);
        change_layout(lay);
        push_console_line(L"Layout -> #" + to_wstring(lay), live_detail::kSky);
        return;
    }
    if (matches(command,L"status") || matches(command,L"summary") || matches(command,L"ls")) {
        push_console_line(std::wstring(s.name) + L"  /  " + env().cluster + L"  (" + s.tabs[active_tab_] + L")", live_detail::kSky);
        for (int i = 0; i < 4; ++i) {
            const int idx = (row / 4) * 4 + i;
            push_console_line(L"  " + label(s, idx) + L"    " + to_wstring(workspace_value(idx)) + L" " + s.metric,
                              idx == row ? live_detail::kGreen : live_detail::kTextNormal);
        }
        trigger_visual_pulse(0, row, -1, s.profile.accent, L"Summary refreshed");
        return;
    }
    bool valid = matches(command,s.profile.quick_command) || matches(command,L"inspect");
    const bool signal = scene_ == Kind::spectrum;
    const int low = signal ? -120 : 0;
    const int high = signal ? 0 : scene_==Kind::leases ? 253 : s.layout == Layout::gantt ? 14 :
        std::wstring_view(s.metric).ends_with(L"%") ? 100 : 99999;
    if (matches(command,L"reset")) {
        desk_.values[row].reset();
        valid = true;
        trigger_visual_pulse(0, row, -1, live_detail::kCyan, label(s,row) + L" reset");
    } else if (matches(command,L"inc") || matches(command,L"dec") || matches(command.substr(0,4),L"add ")) {
        const int before = workspace_value(row);
        int delta = matches(command,L"inc") ? 5 : -5;
        if (matches(command.substr(0,4),L"add ")) {
            const std::wstring arg(command.substr(4));
            wchar_t* end = nullptr;
            errno = 0;
            const long value = std::wcstol(arg.c_str(), &end, 10);
            if (errno == ERANGE || end == arg.c_str() || end != arg.c_str() + arg.size()) {
                push_console_line(L"Expected: add <integer>",live_detail::kAmber);
                return;
            }
            delta = static_cast<int>(value);
        }
        const int after = static_cast<int>(std::clamp<long long>(
            static_cast<long long>(before) + delta, low, high));
        desk_.values[row] = after;
        push_console_line(label(s,row)+L"  "+s.metric+L"   "+to_wstring(before)+L" -> "+to_wstring(after),live_detail::kGreen);
        trigger_visual_pulse(0, row, -1, live_detail::kGreen, label(s,row) + L": " + to_wstring(before) + L" -> " + to_wstring(after));
        return;
    } else if (matches(command.substr(0,4),L"set ") || matches(command,s.commands.back()) || is_run_alias) {
        const int before = workspace_value(row);
        int value = before;
        if (matches(command,s.commands.back()) || is_run_alias) {
            const int step = 2 + (row+workspace_frame_)%5;
            const auto log = [&](const std::wstring& msg) {
                push_console_line(current_clock_hms()+L"  "+label(s,row)+L"  "+msg,live_detail::kCyan);
            };
            switch (scene_) {
            case Kind::winbox: case Kind::matrix:
                value = before + step*4; log(L"RX sample collected  interval=1s"); break;
            case Kind::unifi: case Kind::ad: case Kind::policy: case Kind::zabbix:
                value = before + (row%2 ? -1 : 2); log(L"Inventory refreshed"); break;
            case Kind::fiber: value = before+step; log(L"Optical path measured from termination point"); break;
            case Kind::prtg: case Kind::rdp: case Kind::sip:
                value = std::max(1,before-step); log(L"Round trip sampled  retries=0"); break;
            case Kind::packet: value=before+1; log(L"Frame forwarded to next hop"); break;
            case Kind::spectrum: value=before>-45?before-step:before+step; log(L"Channel sweep complete"); break;
            case Kind::events: value = (before == 219 ? 7036 : (before == 7036 ? 98 : (before == 98 ? 7001 : 219))); log(L"Event log refreshed"); break;
            case Kind::server:
                value=before+step; log(L"Event log refreshed"); break;
            case Kind::hyperv: value=before+512; log(L"Dynamic memory target adjusted by 512 MiB"); break;
            case Kind::veeam: value=std::min(100,before+12); log(value==100?L"Job completed":L"Processing incremental blocks"); break;
            case Kind::vsphere: case Kind::room: case Kind::ups: {
                const int peer=(row+1)%24;
                const int moved=std::max(0,std::min({step,before,100-workspace_value(peer)}));
                desk_.values[peer]=workspace_value(peer)+moved;
                value=before-moved;
                log(L"Transferred "+to_wstring(moved)+L"% to "+label(s,peer));
                break;
            }
            case Kind::vscode: value=std::max(1,before-2); log(L"Formatter removed redundant blank lines"); break;
            case Kind::idea: value=before+4; log(L"Rebuilt symbol index for "+to_wstring(value)+L" lines"); break;
            case Kind::sql: case Kind::dbeaver: case Kind::inventory:
                value=before+step; log(L"Row count refreshed after commit"); break;
            case Kind::merge:
                value=std::max(0,before-1);
                merge_resolved_[static_cast<std::size_t>(row)] = true;
                log(value?L"Hunk resolved":L"No unresolved changes");
                break;
            case Kind::gitlab: value=std::max(1,before+step-4); log(L"Retry completed  exit=0"); break;
            case Kind::postman:
                value=std::max(1,before-step);
                ++postman_req_seq_;
                log(L"HTTP/1.1 200 OK");
                break;
            case Kind::notebook: value=before+16; log(L"Kernel idle  /  appended batch of 16 samples"); break;
            case Kind::jobs: value=before+1; log(L"Job finished  exit=0"); break;
            case Kind::snapshots: value=before+1; log(L"Snapshot committed"); break;
            case Kind::queues: value=before+1; log(L"Publish confirmed"); break;
            case Kind::imports: value=std::max(0,before-1); log(value?L"Row processed":L"Queue empty"); break;
            case Kind::latency: value=before>74?before-step:before+step; log(L"Probe completed"); break;
            case Kind::floor: case Kind::drawio: value=before+1; log(L"Connection added"); break;
            case Kind::equipment: value=std::min(100,before+5); log(L"Charge cycle updated"); break;
            case Kind::vlans: value=before>80?before-step:before+step; log(L"Interface counters sampled"); break;
            case Kind::leases: value=std::min(253,before+2); log(L"Lease expiry extended (+2 active)"); break;
            case Kind::etl: value=before+50; log(L"Batch committed  rows=50"); break;
            case Kind::bms: value=before>=24?22:before+1; log(L"Zone setpoint accepted"); break;
            case Kind::iops: value=before+10; log(L"I/O counters sampled"); break;
            case Kind::uptime: value=before+1; log(L"Health check passed"); break;
            case Kind::excel: case Kind::assets: value=before*9/10; log(L"Recalculated at 90% of previous cost"); break;
            case Kind::powerbi: value=before+step*10; log(L"Dataset refresh complete"); break;
            case Kind::jira:
                value=before+1;
                kanban_stage_[static_cast<std::size_t>(row)] = (kanban_stage_[static_cast<std::size_t>(row)] + 1) % 4;
                log(L"Worklog saved +1h · stage advanced");
                break;
            case Kind::wiki: value=before+1; log(L"Published new page revision"); break;
            case Kind::gantt: value=std::min(high,before+1); log(L"Schedule recalculated"); break;
            default: return;
            }
            value = std::clamp(value, low, high);
            start_live_op(std::wstring(s.commands.back()) + L" · " + label(s, row), s.profile.accent, 72.0f);
        } else {
            const auto arg = command.substr(4);
            const auto digits = arg.substr(arg.starts_with(L"-") ? 1 : 0);
            if (digits.empty() || digits.size()>5 || digits.find_first_not_of(L"0123456789") != std::wstring_view::npos) {
                push_console_line(L"Expected: set <integer>",live_detail::kAmber);
                return;
            }
            value = std::stoi(std::wstring(arg));
        }
        if (value < low || value > high) {
            push_console_line(L"Range: "+to_wstring(low)+L" .. "+to_wstring(high),live_detail::kAmber);
            return;
        }
        desk_.values[row] = value;
        const std::wstring change_msg = label(s,row)+L"  "+s.metric+L"   "+to_wstring(before)+L" -> "+to_wstring(value);
        push_console_line(change_msg,live_detail::kGreen);
        push_workspace_activity(change_msg);
        trigger_visual_pulse(0, row, -1, live_detail::kGreen, label(s,row) + L" " + to_wstring(before) + L" -> " + to_wstring(value));
        return;
    } else if (matches(command,L"next") || matches(command,L"prev")) {
        row = (row + (matches(command,L"next") ? 1 : 23)) % 24;
        valid = true;
        trigger_visual_pulse(0, row, -1, s.profile.accent, label(s,row));
    } else if (matches(command,L"pause") || matches(command,L"resume")) {
        paused_ = matches(command,L"pause");
        valid = true;
        trigger_visual_pulse(0, -1, -1, paused_ ? live_detail::kAmber : live_detail::kGreen, paused_ ? L"Updates paused" : L"Updates live");
    } else if (matches(command.substr(0,5), L"view ")) {
        if(scene_==Kind::ad && matches(command.substr(5),L"Accounts")){
            active_tab_=0;
            valid=true;
        }
        for (int i=0;i<4;++i) if (matches(command.substr(5),s.tabs[i])) {
            active_tab_=i;
            valid=true;
            break;
        }
        if (!valid) for(int i=0;i<3;++i) if(matches(command.substr(5),s.previous_tabs[i])) {
            active_tab_=i+1;
            valid=true;
            break;
        }
        if (valid) trigger_visual_pulse(0, row, -1, s.profile.accent, L"View: " + std::wstring(s.tabs[active_tab_]));
    } else if (matches(command.substr(0,7), L"select ")) {
        for (int i=0;i<24;++i) if (matches(command.substr(7),label(s,i)) ||
                matches(command.substr(7),std::wstring(s.objects[i%4])+L"-"+to_wstring(i+1))) {
            row=i;
            valid=true;
        }
        if (valid) trigger_visual_pulse(0, row, -1, s.profile.accent, L"Selected " + label(s,row));
    }
    if (!valid) {
        push_console_line(L"Unknown query. Type help for available commands.",live_detail::kAmber);
        return;
    }
    const auto current = label(s,row)+L"    "+s.metric+L" = "+to_wstring(workspace_value(row));
    if (matches(command,L"pause") || matches(command,L"resume")) {
        push_console_line(paused_?L"Updates suspended":L"Updates resumed",live_detail::kAmber);
    } else if (matches(command.substr(0,5),L"view ")) {
        push_console_line(std::wstring(s.name)+L"  /  "+s.tabs[active_tab_]+L"   (24 objects)",live_detail::kSky);
    } else if (matches(command,s.profile.quick_command) || matches(command,L"inspect")) {
        push_console_line(std::wstring(s.tabs[active_tab_])+L"    /    "+env().cluster,live_detail::kSky);
        push_console_line(current,live_detail::kGreen);
        if (!desk_.notes[row].empty()) push_console_line(desk_.notes[row]);
    } else push_console_line(current,live_detail::kCyan);
}

std::vector<std::wstring> LiveSceneSession::build_editor_lines(int obj_idx) const {
    const auto* ws = workspaces::lookup(scene_);
    if (!ws) return {};
    const int idx = std::clamp(obj_idx, 0, 23);
    const std::wstring obj = label(*ws, idx);
    const std::wstring base = ws->objects[static_cast<std::size_t>(idx % 4)];
    const std::wstring sym = base.substr(0, base.find(L'.'));
    const int mod = idx / 4;
    const int kind_var = idx % 4;
    const std::wstring cls = env().cluster;
    const std::wstring shard = to_wstring(mod + 1);

    if (scene_ == Kind::jobs || ws->layout == Layout::scripts) {
        if (kind_var == 1) {
            return {
                L"import asyncio, logging, time",
                L"from ops.cache import RedisCluster",
                L"from ops.metrics import Counter",
                L"",
                L"log = logging.getLogger(\"" + obj + L"\")",
                L"EVICTED = Counter('cache_evicted_total', 'Pruned stale keys')",
                L"",
                L"async def prune_shard(cluster: str, ttl_sec: int = " + to_wstring(180 + mod * 60) + L") -> int:",
                L"    started = time.monotonic()",
                L"    async with RedisCluster(cluster, shard=" + shard + L") as rds:",
                L"        keys = await rds.scan_expired(prefix='" + sym + L":', limit=1000)",
                L"        deleted = await rds.unlink_batch(keys) if keys else 0",
                L"    EVICTED.inc(deleted)",
                L"    log.info('[" + obj + L"] pruned %d keys in %.1f ms', deleted, (time.monotonic()-started)*1000)",
                L"    return deleted",
                L"",
                L"if __name__ == '__main__':",
                L"    asyncio.run(prune_shard('" + cls + L"'))",
            };
        }
        if (kind_var == 2) {
            return {
                L"import hashlib, json, logging",
                L"from ops.directory import LdapClient, GroupSync",
                L"",
                L"log = logging.getLogger(\"" + obj + L"\")",
                L"CLUSTER = \"" + cls + L"\"",
                L"",
                L"def diff_memberships(upstream: dict, local: dict) -> list[tuple[str, str]]:",
                L"    changes = []",
                L"    for grp, members in upstream.items():",
                L"        if set(members) != set(local.get(grp, [])):",
                L"            changes.append((grp, hashlib.sha256(json.dumps(sorted(members)).encode()).hexdigest()[:10]))",
                L"    return changes",
                L"",
                L"def run_sync() -> int:",
                L"    client = LdapClient(cluster=CLUSTER, shard=" + shard + L")",
                L"    delta = diff_memberships(client.fetch_groups(), GroupSync.snapshot())",
                L"    GroupSync.apply(delta)",
                L"    log.info('[" + obj + L"] applied %d directory changes', len(delta))",
                L"    return len(delta)",
            };
        }
        static constexpr const wchar_t* kTasks[] = {L"collect_hosts", L"prune_cache", L"sync_groups", L"export_csv"};
        const std::wstring task = kTasks[kind_var];
        return {
            L"import logging, time",
            L"from argparse import ArgumentParser",
            L"",
            L"from ops.db import session",
            L"from ops.tasks import " + task,
            L"",
            L"log = logging.getLogger(\"" + obj + L"\")",
            L"CLUSTER = \"" + cls + L"\"",
            L"",
            L"def main(batch_size: int) -> int:",
            L"    started = time.monotonic()",
            L"    with session(cluster=CLUSTER) as db:",
            L"        rows = " + task + L"(db, batch_size=batch_size, shard=" + shard + L")",
            L"        db.commit()",
            L"    log.info('[" + obj + L"] processed %d rows in %.1f ms', rows, (time.monotonic()-started)*1000)",
            L"    return rows",
            L"",
            L"if __name__ == '__main__':",
            L"    parser = ArgumentParser(prog='" + obj + L".py')",
            L"    parser.add_argument('--batch-size', type=int, default=" + to_wstring(250 + kind_var * 250) + L")",
            L"    args = parser.parse_args()",
            L"    main(args.batch_size)",
        };
    }
    if (scene_ == Kind::sql) {
        const std::wstring tbl = L"dbo." + base;
        if (kind_var == 1 || kind_var == 3) {
            return {
                L"-- Performance & index diagnostics: " + obj + L" (" + cls + L")",
                L"SELECT TOP (25) qs.execution_count, qs.total_elapsed_time / 1000 AS total_ms,",
                L"       qs.total_logical_reads / NULLIF(qs.execution_count, 0) AS avg_reads,",
                L"       DB_NAME(st.dbid) AS db_name",
                L"FROM sys.dm_exec_query_stats AS qs",
                L"CROSS APPLY sys.dm_exec_sql_text(qs.sql_handle) AS st",
                L"WHERE st.text LIKE '%" + base + L"%'",
                L"ORDER BY qs.total_elapsed_time DESC;",
                L"GO",
                L"",
                L"SELECT i.name AS index_name, ips.avg_fragmentation_in_percent AS frag_pct, ips.page_count",
                L"FROM sys.dm_db_index_physical_stats(DB_ID(), OBJECT_ID('" + tbl + L"'), NULL, NULL, 'LIMITED') AS ips",
                L"JOIN sys.indexes AS i ON i.object_id = ips.object_id AND i.index_id = ips.index_id",
                L"WHERE ips.page_count > 128",
                L"ORDER BY ips.avg_fragmentation_in_percent DESC;",
                L"GO",
                L"",
                L"UPDATE STATISTICS " + tbl + L" WITH SAMPLE 25 PERCENT;",
                L"GO",
            };
        }
        return {
            L"-- Query worksheet: " + obj + L" (" + cls + L")",
            L"SELECT TOP (" + to_wstring(50 + idx * 10) + L") region, status, COUNT(*) AS total",
            L"FROM " + tbl + L" AS t",
            L"WHERE t.cluster = '" + cls + L"' AND t.status = 'active'",
            L"GROUP BY region, status",
            L"ORDER BY total DESC;",
            L"GO",
            L"",
            L"WITH recent_" + to_wstring(idx + 1) + L" AS (",
            L"    SELECT id, account_id, amount, updated_at",
            L"    FROM " + tbl,
            L"    WHERE updated_at >= DATEADD(hour, -" + to_wstring(6 + kind_var * 6) + L", SYSUTCDATETIME())",
            L")",
            L"SELECT TOP (100) r.account_id, SUM(r.amount) AS net_total",
            L"FROM recent_" + to_wstring(idx + 1) + L" AS r",
            L"GROUP BY r.account_id",
            L"ORDER BY net_total DESC;",
            L"GO",
            L"",
            L"SELECT session_id, status, wait_type, total_elapsed_time",
            L"FROM sys.dm_exec_requests",
            L"WHERE database_id = DB_ID('" + cls + L"')",
            L"ORDER BY total_elapsed_time DESC;",
            L"GO",
        };
    }
    if (scene_ == Kind::wiki) {
        if (kind_var == 1 || kind_var == 3) {
            return {
                L"# Architecture RFC: " + obj + L" (" + cls + L")",
                L"Status: Approved · Owner: SRE Platform · Revision #" + to_wstring(workspace_value(idx)),
                L"1. Problem statement",
                L"Reduce p99 tail latency on " + base + L" during regional traffic spikes on shard-" + shard + L".",
                L"2. Proposed design",
                L"Introduce bounded write-behind cache with deterministic CRC32C checksum validation.",
                L"Enforce strict 250 ms RPC deadlines and circuit-breaking per upstream tenant.",
                L"3. Capacity & SLO impact",
                L"Target availability: 99.99% · Error budget burn alert at 2% over 1h window.",
                L"Peak memory overhead remains under 1.8 GiB per worker node across " + cls + L".",
                L"4. Rollout & verification",
                L"Deploy to canary pool (10%) -> observe 30m -> expand to 100% in 4 batches.",
                L"5. Rollback plan",
                L"Flip feature flag `" + sym + L".v2.enabled=false` and drain in-flight batches.",
            };
        }
        return {
            L"# Runbook: " + obj + L" (" + cls + L")",
            L"Scope: " + base + L" continuity procedure for cluster " + cls + L" (rev " + to_wstring(workspace_value(idx)) + L").",
            L"Validate the latest checkpoint and confirm replication lag < 50 ms before cutover.",
            L"1. Pre-flight verification",
            L"Compare active revision of " + obj + L" against approved release tag.",
            L"Verify zero firing P1 alerts in Alertmanager and healthy quorum across AZs.",
            L"2. Execution steps",
            L"Drain traffic from batch-" + shard + L" nodes gradually (25% serial).",
            L"Apply " + base + L" state transition and verify downstream acknowledgements.",
            L"3. Post-change validation",
            L"Inspect p99 latency, error budget burn, and queue depth for 10 minutes.",
            L"Confirm synthetic probes return HTTP 200 across all edge PoPs.",
            L"4. Rollback criteria",
            L"Revert immediately if 5xx error rate exceeds 0.25% or replication stalls.",
            L"Restore previous snapshot and log incident timeline in #sre-ops.",
            L"5. Sign-off & audit",
            L"Attach verification output and ticket OPS-" + to_wstring(480 + idx) + L" to change record.",
            L"Update owner schedule and publish revision #" + to_wstring(workspace_value(idx) + 1) + L".",
        };
    }
    if (scene_ == Kind::notebook) {
        const std::wstring var = base + L"_" + to_wstring(idx + 1);
        if (kind_var == 1 || kind_var == 3) {
            return {
                L"import pandas as pd, numpy as np",
                L"from scipy import stats",
                L"raw = pd.read_parquet('s3://" + cls + L"/metrics/" + obj + L"_shard" + shard + L".parquet')",
                L"raw['ts'] = pd.to_datetime(raw['ts'], utc=True)",
                L"win = raw.set_index('ts').resample('5min').agg({'p95': 'mean', 'err_rate': 'max'}).dropna()",
                L"z = np.abs(stats.zscore(win['p95']))",
                L"spikes = win[z > 2.5]",
                L"print(f'[" + obj + L"] found {len(spikes)} latency spikes (max={win[\"p95\"].max():.1f} ms)')",
                L"slope, intercept, r_val, p_val, _ = stats.linregress(np.arange(len(win)), win['p95'])",
                L"print(f'trend slope={slope:.4f} ms/step, R^2={r_val**2:.3f}, p={p_val:.4g}')",
                L"win[['p95', 'err_rate']].tail(8)",
                L"win.to_parquet('out/" + obj + L"_trend.parquet')",
            };
        }
        return {
            L"import pandas as pd, numpy as np",
            L"df = pd.read_parquet('s3://" + cls + L"/telemetry/" + obj + L".parquet')",
            var + L" = df.groupby(['region', 'pool'])['p95'].agg(['mean', 'max', 'count'])",
            var + L".sort_values('max', ascending=False).head(10)",
            L"df['delta'] = df['p95'] - df['p95'].rolling(" + to_wstring(7 + (idx % 5)) + L").median()",
            L"outliers = df[df['delta'] > df['delta'].std() * 2.0]",
            L"print(f'" + obj + L": {len(outliers)} anomalies / {len(df)} samples')",
            L"quantiles = df['p95'].quantile([0.50, 0.90, 0.95, 0.99]).round(2)",
            L"quantiles.to_frame(name='" + obj + L"')",
            L"ts = df.set_index(pd.to_datetime(df['ts'])).sort_index()",
            L"hourly = ts['p95'].resample('15min').mean().dropna()",
            L"hourly.describe().round(3)",
            L"corr = df[['p95', 'cpu', 'iops', 'err_rate']].corr().round(3)",
            L"corr",
            L"export_path = f'reports/" + obj + L"_summary.csv'",
            L"hourly.to_csv(export_path)",
            L"print('Saved:', export_path)",
            L"df.tail(5)",
        };
    }
    if (scene_ == Kind::idea) {
        if (kind_var == 1 || kind_var == 3) {
            return {
                L"package com.corp." + (mod ? L"module" + to_wstring(mod) : L"core"),
                L"",
                L"import kotlinx.coroutines.flow.*",
                L"import java.time.Duration",
                L"",
                L"class " + sym + L"Pipeline(private val cluster: String = \"" + cls + L"\") {",
                L"    fun streamUpdates(shard: Int = " + shard + L"): Flow<MetricSample> = flow {",
                L"        var cursor = checkpointStore.load(\"" + obj + L"\", shard)",
                L"        while (currentCoroutineContext().isActive) {",
                L"            val batch = upstream.poll(cursor, limit = 128)",
                L"            batch.forEach { emit(it) }",
                L"            cursor = batch.lastOrNull()?.offset ?: cursor",
                L"            delay(Duration.ofMillis(120L).toMillis())",
                L"        }",
                L"    }.buffer(capacity = 256)",
                L"",
                L"    fun metricsTag(): String = \"$cluster:" + obj + L":shard-" + shard + L"\"",
                L"}",
            };
        }
        return {
            L"package com.corp." + (mod ? L"module" + to_wstring(mod) : L"core"),
            L"",
            L"import kotlinx.coroutines.withTimeout",
            L"",
            L"class " + sym + L"Service(private val cluster: String = \"" + cls + L"\") {",
            L"    suspend fun resolve(id: Long): Result<Snapshot> = withTimeout(250L) {",
            L"        val key = CacheKey(\"" + obj + L"\", id)",
            L"        cache[key]?.let { return@withTimeout Result.success(it) }",
            L"        val loaded = store.findByKey(key) ?: return@withTimeout Result.empty()",
            L"        cache.put(key, loaded)",
            L"        Result.success(loaded)",
            L"    }",
            L"",
            L"    fun healthCheck(): Status = Status(cluster, active = true, revision = " + to_wstring(100 + idx) + L")",
            L"",
            L"    suspend fun invalidateBatch(ids: List<Long>): Int {",
            L"        var evicted = 0",
            L"        for (id in ids) { if (cache.remove(CacheKey(\"" + obj + L"\", id))) evicted++ }",
            L"        events.publish(\"" + obj + L".evicted\", evicted)",
            L"        return evicted",
            L"    }",
            L"}",
        };
    }
    // TypeScript / Git Merge: distinct file templates per idx % 4
    if (kind_var == 1) {
        return {
            L"// Middleware: " + obj + L"  |  Cluster: " + cls,
            L"import { Request, Response, NextFunction } from './http';",
            L"import { RateLimiter, Telemetry } from './runtime';",
            L"",
            L"const limiter = new RateLimiter({ rpm: " + to_wstring(600 + mod * 150) + L", burst: 40 });",
            L"",
            L"export async function guard_" + sym + L"(req: Request, res: Response, next: NextFunction) {",
            L"    const startedAt = performance.now();",
            L"    const token = req.header('x-tenant-id') ?? 'anonymous';",
            L"    if (!limiter.allow(token)) {",
            L"        Telemetry.inc('" + sym + L".rate_limited', { cluster: '" + cls + L"' });",
            L"        return res.status(429).json({ error: 'rate_limit_exceeded', retryAfterSec: 5 });",
            L"    }",
            L"    try {",
            L"        await next();",
            L"    } finally {",
            L"        Telemetry.histogram('" + sym + L".req_ms', performance.now() - startedAt);",
            L"    }",
            L"}",
        };
    }
    if (kind_var == 2) {
        return {
            L"// Reconciler worker: " + obj + L"  |  Shard: " + shard,
            L"import { QueueClient, Checkpoint, logger } from './worker';",
            L"",
            L"export class " + sym + L"Worker {",
            L"    private active = true;",
            L"    constructor(private readonly queue: QueueClient, private readonly cluster = '" + cls + L"') {}",
            L"",
            L"    async runBatch(limit = " + to_wstring(64 + mod * 32) + L"): Promise<number> {",
            L"        const msgs = await this.queue.pull('" + obj + L"', { maxMessages: limit, waitMs: 200 });",
            L"        let acked = 0;",
            L"        for (const msg of msgs) {",
            L"            if (await this.applyIdempotent(msg)) { await msg.ack(); acked++; }",
            L"        }",
            L"        logger.info('[" + obj + L"] committed %d/%d messages', acked, msgs.length);",
            L"        return acked;",
            L"    }",
            L"",
            L"    stop(): void { this.active = false; }",
            L"}",
        };
    }
    return {
        L"// File: " + obj + L"  |  Cluster: " + cls,
        L"import { Context, Telemetry, CacheEntry } from './runtime';",
        L"",
        L"export async function load_" + sym + L"(ctx: Context): Promise<CacheEntry | null> {",
        L"    const key = normalizeKey(\"" + obj + L"\", ctx.request.id);",
        L"    const cached = await ctx.cache.get(key);",
        L"    if (cached && cached.ttlMs > 0) return cached;",
        L"    const fresh = await ctx.store.fetch(key, { shard: " + shard + L" });",
        L"    if (fresh) await ctx.cache.set(key, fresh, { ttlSec: " + to_wstring(30 + kind_var * 30) + L" });",
        L"    return fresh;",
        L"}",
        L"",
        L"export function normalizeKey(scope: string, rawId: string): string {",
        L"    return `${scope}:${rawId.trim().toLowerCase()}`;",
        L"}",
        L"",
        L"export async function reconcile_" + sym + L"(ctx: Context, ids: string[]): Promise<number> {",
        L"    let updated = 0;",
        L"    for (const id of ids) {",
        L"        const entry = await load_" + sym + L"(ctx);",
        L"        if (entry) { Telemetry.inc(\"" + sym + L".hit\"); updated++; }",
        L"    }",
        L"    return updated;",
        L"}",
    };
}

// Coordinates are small logical pixel offsets, bounded by the viewport and the 24 records.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4244)
#endif
void LiveSceneSession::render_workspace(const live_detail::LiveDrawCtx& c) {
    using live_detail::HitKind;
    using workspaces::View;
    const auto& s=*workspaces::lookup(scene_);
    const auto layout=s.layout;
    const int tab=active_tab_, sel=selected_row_[0], frame=workspace_frame_;
    const int initial_palette = (variant_ + static_cast<int>(scene_) / 3) % live_detail::kPaletteCount;
    const Color accent = palette_idx_ == initial_palette ? s.profile.accent : c.pal->accent_primary;
    const Color bg = c.pal->bg_void, panel = c.pal->bg_panel;
    const Color ink = 0xdbe6ef, muted = 0xa3b2c6, edge = c.pal->border_dim, green = 0x54d7a4;
    const float W=c.width,H=c.height;
    auto text=[&](std::wstring_view value,float x,float y,float w,Color color,IDWriteTextFormat* font=nullptr,float h=22) {
        c.text(value,font?font:c.ui_sm,x,y,w,h,color);
    };
    auto draw_completion = [&](std::wstring_view prefix, float x, float y, float width, IDWriteTextFormat* font) {
        const auto part = editor_completion();
        if (part.empty() || !c.dwrite || !font || prefix.empty() || prefix.back() == L' ' ||
            part.find_first_not_of(L' ') == std::wstring_view::npos) return;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (FAILED(c.dwrite->CreateTextLayout(prefix.data(), static_cast<UINT32>(prefix.size()),
                                             font, 8192.f, 22.f, &layout))) return;
        DWRITE_TEXT_METRICS metrics{};
        if (FAILED(layout->GetMetrics(&metrics))) return;
        const float offset = metrics.widthIncludingTrailingWhitespace + 2.f;
        if (offset < width) c.text(part, font, x + offset, y, width - offset, 22.f, muted, .55f);
    };
    auto hit=[&](float x,float y,float w,float h,int i) {
        c.add_hit(x,y,w,h,HitKind::select_row,0,i);
        const float ps = pulse_strength(0, i, -1);
        if (ps > 0.05f) c.fill_rect(x, y, w, h, pulse_.color, 0.22f * ps);
        if(i==sel) c.draw_rect(x,y,w,h,accent,2);
        else if(c.mouse_x>=x && c.mouse_x<x+w && c.mouse_y>=y && c.mouse_y<y+h) c.fill_rect(x,y,w,h,accent,0.13f);
    };
    auto value=[&](int i){return workspace_value(i);};
    auto metric=[&](int i){return to_wstring(value(i))+L"  "+s.metric;};
    auto box=[&](float x,float y,float w,float h) {
        c.fill_rect(x,y,w,h,panel);c.draw_rect(x,y,w,h,edge);
    };
    c.fill_rect(0,0,W,H,bg);
    const bool classic=layout==Layout::tree || layout==Layout::table || layout==Layout::sheet || layout==Layout::backup;
    const Color bar=c.pal->bg_header;
    const Color title=ink;
    c.fill_rect(0,0,W,32,bar);
    // Distinct tool families use different glyphs and navigation styles.
    const bool code = layout==Layout::scripts || layout==Layout::editor || layout==Layout::diff || layout==Layout::json || layout==Layout::notebook;
    const bool telemetry = layout==Layout::waves || layout==Layout::logic || layout==Layout::sensors;
    if (code) text(L"</>",6,5,28,accent,c.mono_bold);
    else if (telemetry) {
        for(int j=0;j<5;++j)c.line(7+j*4,16+6*std::sin(j*2.f),11+j*4,16+6*std::sin((j+1)*2.f),accent,2);
    } else if (classic) {
        c.draw_rect(8,8,17,16,accent,2);
        c.line(9,13,24,13,accent,2);
        c.line(14,14,14,23,accent);
    } else {
        c.line(10,21,17,10,accent,2);
        c.line(17,10,25,21,accent,2);
        c.circle(10,21,3,accent); c.circle(17,10,3,accent); c.circle(25,21,3,accent);
    }
    const std::wstring dirty_mark = (is_editor_workspace(scene_) && editor_.dirty) ? L"  ●" : L"";
    text(std::wstring(s.name)+L"     /     "+env().cluster+L"    —    "+label(s,sel)+dirty_mark,34,5,W-380,title,c.ui_bold);
    if (live_op_.active) {
        const float op_w = 220.f, op_x = W - 320.f;
        c.fill_round(op_x, 5.f, op_w, 22.f, 3.f, bg);
        c.draw_round(op_x, 5.f, op_w, 22.f, 3.f, live_op_.color, 1.f, 0.7f);
        text(live_op_.label + L" " + to_wstring(static_cast<int>(live_op_.pct)) + L"%", op_x + 7.f, 5.f, op_w - 14.f, title, c.mono_xs, 15.f);
        c.meter_bar(op_x + 6.f, 22.f, op_w - 12.f, 3.f, live_op_.pct / 100.f, live_op_.color);
    } else if (!action_banner_.empty()) {
        const float a = std::clamp(action_banner_ttl_ / 0.6f, 0.25f, 1.f);
        const float bw = 246.f, bx = W - 344.f;
        c.fill_round(bx, 5.f, bw, 22.f, 3.f, live_detail::kGreenSoft, 0.75f * a);
        c.draw_round(bx, 5.f, bw, 22.f, 3.f, green, 1.f, 0.6f * a);
        c.text(action_banner_, c.mono_xs, bx + 6.f, 5.f, bw - 12.f, 22.f, green, a, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    c.draw_win_controls(W-5,2,28);
    c.fill_rect(0,32,W,34,panel);
    float tw=std::min(classic?112.f:146.f,(W-118)/4);
    for(int j=0;j<4;++j){
        float x=8+j*tw;
        const bool hov = c.hovered(x, 32, tw, 34);
        if (classic) {
            if (hov && j != tab) c.fill_rect(x, 36, tw-2, 26, c.pal->bg_header_active);
            c.draw_rect(x,36,tw-2,26,j==tab?accent:(hov?ink:edge));
        } else if (telemetry && (j==tab || hov)) c.fill_round(x,35,tw-4,28,12,accent,j==tab?.18f:.09f);
        else if (code) {
            c.fill_rect(x,32,tw-1,34,j==tab?bg:(hov?c.pal->bg_header_active:bar));
            if (j==tab) c.fill_rect(x,32,tw,2,accent);
        } else {
            if (hov && j != tab) c.fill_rect(x, 34, tw-2, 30, c.pal->bg_header_active, 0.65f);
            if (j==tab) c.fill_rect(x,63,tw,3,accent);
        }
        text(s.tabs[j],x+9,38,tw-12,(j==tab||hov)?accent:muted,code?c.mono_sm:classic?c.ui_sm:c.ui_bold);
        c.add_hit(x,32,tw,34,HitKind::select_tab,j);
    }
    // Inline interactive formula / URL / filter bar for non-editor GUI workspaces
    const bool show_gui_bar = is_gui_typing_scene(scene_) && !is_editor_workspace(scene_) && (W - 4 * tw > 480.f);
    if (show_gui_bar) {
        const float gx = 16.f + 4.f * tw;
        const float gw = std::max(140.f, (W - 294.f) - gx);
        const bool ghov = c.hovered(gx, 37.f, gw, 23.f);
        const bool active_bar = workspace_bar_focused_ || !workspace_bar_input_.empty() || !active_filter_.empty();
        c.fill_round(gx, 37.f, gw, 23.f, 3.f, bg);
        c.draw_round(gx, 37.f, gw, 23.f, 3.f, (active_bar || ghov) ? accent : edge, active_bar ? 1.3f : 1.0f);
        const wchar_t* prefix = scene_ == Kind::excel ? L"fx  " : (scene_ == Kind::postman ? L"GET " : L"⌕  ");
        std::wstring content;
        if (!workspace_bar_input_.empty()) content = workspace_bar_input_;
        else if (!active_filter_.empty()) content = active_filter_;
        else if (scene_ == Kind::excel) {
            content = L"=B" + to_wstring(sel + 2) + L"*1.00  (" + label(s, sel) + L" = " + to_wstring(value(sel)) + L")";
        } else if (scene_ == Kind::postman) {
            content = !postman_last_url_.empty() ? postman_last_url_
                    : (L"/v2/" + std::wstring(s.objects[sel % 4]) + L"/" + to_wstring(1001 + sel));
        } else content = L"Filter " + std::wstring(s.name) + L"… (type to filter, Enter to apply)";
        const bool caret = workspace_bar_focused_ && ((static_cast<int>(elapsed_ * 2.2f) % 2) == 0);
        text(std::wstring(prefix) + content + (caret ? L"▏" : L""), gx + 8.f, 38.f, gw - 16.f,
             active_bar ? ink : muted, c.mono_xs, 21.f);
        c.add_hit(gx, 37.f, gw, 23.f, HitKind::edit_workspace_bar);
    }
    if (W-4*tw > 310)
        c.action_btn(W-282,38,164,21,s.commands.back(),accent,HitKind::panel_action,15);
    const bool con_hov = c.hovered(W-108, 32, 108, 34);
    if (con_hov || console_open_) c.fill_rect(W-108, 34, 104, 30, accent, console_open_ ? 0.16f : 0.10f);
    text(L">_  Console",W-97,38,94,(con_hov || console_open_) ? title : accent,c.mono_bold);
    c.add_hit(W-108,32,108,34,HitKind::toggle_console);
    c.fill_rect(0,H-24,W,24,bar);
    const bool pause_hov = c.hovered(0, H-24, 108, 24);
    if (pause_hov) c.fill_rect(0, H-24, 108, 24, c.pal->bg_header_active);
    const std::wstring filter_tag = active_filter_.empty() ? L"" : (L"     [filter: " + active_filter_ + L"]");
    text(std::wstring(paused_?L"II  Hold":s.hz?L"●  Live":L"Ready")+L"      "+s.tabs[tab]+L"     /     "+label(s,sel)+L"     /     "+metric(sel)+filter_tag,12,H-23,W-130,title,c.mono_sm);
    c.add_hit(0,H-24,108,24,HitKind::toggle_pause);
    text(to_wstring(sel+1)+L"  /  24",W-90,H-23,88,title,c.mono_sm);
    const auto fields=workspaces::report_fields(scene_);
    const auto view=s.views[tab];
    const bool list=view==View::ranking || view==View::groups || view==View::budget || view==View::timeline;
    const bool nav=W>=880 && !list && (view!=View::primary || layout==Layout::scripts || (classic && layout!=Layout::sheet) || layout==Layout::editor || layout==Layout::json || layout==Layout::document || layout==Layout::snapshots || layout==Layout::sensors);
    const float X=nav?std::min(242.f,W*.19f):8.f,Y=74,B=H-32,A=W-X-8,D=B-Y;
    if(nav) {
        box(0,68,X-8,H-94);
        text(layout==Layout::json?L"Collections":code?L"Explorer":fields.key,14,78,X-26,accent,c.ui_bold);
        const int n=std::clamp(int((D-40)/24),1,30);
        std::array<int,30> visible{};
        int count=0,cursor=0;
        for(int g=0;g<6;++g){
            visible[count++]=-1-g;
            if(g==sel/4)cursor=count-1;
            if(desk_.folded[g])continue;
            for(int j=0;j<4;++j){
                if(4*g+j==sel)cursor=count;
                visible[count++]=4*g+j;
            }
        }
        const int first=std::clamp(cursor-n/2,0,std::max(0,count-n));
        for(int j=0;j<n && first+j<count;++j){
            const int i=visible[first+j];
            const float y=108+j*24.f;
            if(i<0){
                const int g=-i-1;
                std::wstring groupName=std::wstring(env().cluster)+L" / "+to_wstring(g+1);
                if(layout==Layout::json)groupName=L"v2   /   "+to_wstring(1001+4*g)+L" – "+to_wstring(1004+4*g);
                else if(scene_==Kind::vscode||scene_==Kind::idea||scene_==Kind::merge)
                    groupName=g?L"src/module"+to_wstring(g):L"src";
                else if(layout==Layout::scripts)groupName=L"ops/jobs   /   "+to_wstring(g+1);
                const bool ghov = c.hovered(2, y, X-12, 24);
                if (ghov) c.fill_rect(2, y, X-12, 24, c.pal->bg_header_active);
                text((desk_.folded[g]?L"▸  ":L"▾  ")+groupName,12,y,X-24,ghov?ink:muted,c.ui_bold);
                c.add_hit(2,y,X-12,24,HitKind::panel_action,20+g);
                continue;
            }
            if(i==sel)c.fill_rect(2,y,X-12,24,accent,.14f);
            c.line(18,y,18,y+24,edge);
            auto caption=label(s,i);
            if(layout==Layout::json)caption=std::wstring(fields.groups[i%4])+L"  /"+s.objects[i%4]+L"/"+to_wstring(1001+i);
            else if(layout==Layout::scripts)caption+=L".py";
            else if(caption.find(L'/')!=std::wstring::npos)caption=caption.substr(caption.rfind(L'/')+1);
            text(caption,32,y,X-44,ink,code?c.mono_sm:c.ui_sm);
            hit(2,y,X-12,24,i);
        }
    }
    c.push_clip(X,Y,A,D);
    const int page=sel/12*12;
    auto grid=[&](float x,float y,float w,float h,float step){
        for(float u=x;u<x+w;u+=step)c.line(u,y,u,y+h,edge);
        for(float v=y;v<y+h;v+=step)c.line(x,v,x+w,v,edge);
    };
    const auto object=label(s,sel);
    auto chart=[&](int row,float x,float y,float width,float height,int samples,Color color){
        int lo=value(row),hi=lo;
        for(int k=1;k<samples;++k){
            const int v=workspace_sample(row,k);
            lo=std::min(lo,v); hi=std::max(hi,v);
        }
        auto ordinate=[&](int age){
            return y+height*(hi==lo?.5f:.91f-.82f*(workspace_sample(row,age)-lo)/(hi-lo));
        };
        const float dx=width/(samples-1);
        float prev=ordinate(samples-1);
        for(int k=1;k<samples;++k){
            const float yy=ordinate(samples-1-k);
            c.line(x+(k-1)*dx,prev,x+k*dx,yy,color,1.6f);
            prev=yy;
        }
        c.circle(x+width,prev,2.6f,color);
        return std::pair{lo,hi};
    };
    if(view==View::timeline){
        // Each trace uses the same five-second samples as the CLI.
        const int count=D>=660?6:D>=440?4:3;
        const float rh=(D-38)/count;
        const int first=std::clamp(sel-count/2,0,24-count);
        const float left=X+std::min(190.f,A*.24f),width=A-(left-X)-90;
        text(s.metric,X+9,Y+4,130,accent,c.mono_bold);
        for(int k=0;k<=5;++k){
            const float x=left+k*width/5;
            text(relative_clock_hms(300-60*k),x-26,Y+4,78,muted,c.mono_xs);
            c.line(x,Y+31,x,B,edge);
        }
        for(int j=0;j<count;++j){
            const int i=first+j;
            const float y=Y+34+j*rh;
            c.line(X,y,X+A,y,edge);
            if(i==sel)c.fill_rect(X,y,A,rh,accent,.07f);
            text(label(s,i),X+10,y+8,left-X-14,ink,c.ui_bold);
            text(metric(i),X+10,y+32,left-X-14,green,c.mono_sm);
            auto [lo,hi]=chart(i,left,y+6,width,rh-12,61,i==sel?accent:green);
            text(to_wstring(hi),left+width+15,y+6,70,muted,c.mono_sm);
            text(to_wstring(lo),left+width+15,y+rh-28,70,muted,c.mono_sm);
            hit(X,y,A,rh,i);
        }
    }else if(view==View::ranking || view==View::groups || view==View::budget){
        const bool grouped=view!=View::ranking, budget=view==View::budget;
        std::array<int,24> order{};
        int maxValue=1;
        for(int i=0;i<24;++i){order[i]=i;maxValue=std::max(maxValue,std::abs(value(i)));}
        auto group=[&](int row){return std::wstring_view(fields.groups[row%4]);};
        std::sort(order.begin(),order.end(),[&](int a,int b){
            if(grouped && group(a)!=group(b))return group(a)<group(b);
            return value(a)==value(b)?a<b:value(a)>value(b);
        });
        const auto current=static_cast<int>(std::find(order.begin(),order.end(),sel)-order.begin());
        const float side=grouped && A>=760?A*.28f:0;
        if(side){
            box(X,Y,side-10,D);
            text(fields.dimension,X+16,Y+10,side-30,accent,c.ui_bold);
            float y=Y+48;
            for(int j=0;j<24;){
                int start=j,total=0;
                while(j<24 && group(order[j])==group(order[start])) total+=value(order[j++]);
                const auto name=group(order[start]);
                const float h=std::min(98.f,(D-50)/4);
                if(group(sel)==name)c.fill_rect(X+1,y,side-12,h,accent,.10f);
                text(name,X+16,y+6,side-37,ink,c.mono_bold);
                text(to_wstring(j-start)+L"   /   24",X+16,y+29,side-34,muted,c.mono_sm);
                if(budget)text(to_wstring(total)+L" EUR",X+side*.47f,y+29,side*.5f-17,green,c.mono_sm);
                c.fill_rect(X+15,y+h-12,(side-42)*(j-start)/24,3,accent);
                c.add_hit(X,y,side-10,h,HitKind::select_row,0,order[start]);
                y+=h;
            }
        }
        const float x=X+side,w=A-side;
        const float rh=std::clamp((D-40)/24,21.f,35.f);
        const int count=std::clamp(int((D-40)/rh),1,24);
        const int first=std::clamp(current-count/2,0,24-count);
        const wchar_t* headers[]={L"#",fields.key,fields.dimension,s.metric,budget?L"Share of department":L"Relative scale",L"State"};
        const float stops[]={0,.065f,.30f,.49f,.63f,.84f,1};
        c.fill_rect(x,Y,w,32,bar);
        for(int k=0;k<6;++k)text(headers[k],x+w*stops[k]+7,Y+5,w*(stops[k+1]-stops[k])-10,muted,c.ui_bold);
        for(int j=0;j<count;++j){
            int rank=first+j,i=order[rank];
            const float y=Y+35+j*rh;
            if(i==sel||j%2)c.fill_rect(x,y,w,rh,accent,i==sel?.13f:.035f);
            const std::wstring cells[]={to_wstring(rank+1),label(s,i),fields.groups[i%4],to_wstring(value(i)),L"",fields.state};
            for(int k=0;k<6;++k)text(cells[k],x+w*stops[k]+7,y,w*(stops[k+1]-stops[k])-10,k==5?green:ink,c.mono_sm,rh);
            int scale=maxValue;
            if(budget){
                scale=0;
                for(int peer:order)if(group(peer)==group(i))scale+=value(peer);
            }
            c.fill_rect(x+w*.63f+7,y+rh*.38f,w*.18f*std::abs(value(i))/std::max(1,scale),rh*.24f,accent);
            c.line(x,y+rh,x+w,y+rh,edge);
            hit(x,y,w,rh,i);
        }
    }else if(view==View::dhcp){
        const std::wstring gateway=fields.groups[sel%4];
        const std::wstring prefix=gateway.substr(0,gateway.rfind('.')+1);
        box(X,Y,A,D);
        text(object+L"    "+prefix+L"0/24     •     "+metric(sel),X+14,Y+8,A-25,accent,c.mono_bold);
        if(tab==3){
            const std::wstring options[]={L"003    Router               "+gateway,L"006    DNS Servers          10.0.0.10, 10.0.0.11",L"015    DNS Domain Name      "+std::wstring(env().fqdn),L"051    Lease Time           86400 s",L"058    Renewal Time         43200 s",L"059    Rebinding Time       75600 s"};
            for(int k=0;k<6;++k)text(options[k],X+18,Y+52+k*28,A-32,ink,c.mono_md);
        }else{
            text(L"IP address             Client ID                Hostname                    Type",X+14,Y+44,A-26,muted,c.mono_sm);
            const int count=std::min(tab==1?value(sel):4,int((D-80)/24));
            for(int k=0;k<count;++k){
                const auto mac=mix(sel*521u+k);
                wchar_t line[180]{};
                std::swprintf(line,std::size(line),L"%-22ls 02-16-%02X-%02X-%02X-%02X        %-27ls %ls",
                    (prefix+to_wstring(2+k)).c_str(),mac>>24,(mac>>16)&255,(mac>>8)&255,mac&255,
                    (object+L"-ws"+to_wstring(101+k)).c_str(),k<4?L"Reservation":L"DHCP");
                text(line,X+14,Y+74+k*24,A-30,k<4?green:ink,c.mono_sm);
            }
        }
    }else if(view!=View::primary){
        // A read-only preview uses the same selected target and report renderer as Enter.
        const int op=view==View::history?1:view==View::source?2:0;
        const bool http=view==View::http;
        const bool git=view==View::history||view==View::source;
        const float split=Y+std::clamp(D*.36f,120.f,214.f);
        box(X,Y,A,split-Y-6);
        box(X,split,A,B-split);
        const auto query=report_query(sel,op);
        text(query,X+15,Y+10,A-32,accent,c.mono_bold);
        c.line(X,Y+43,X+A,Y+43,edge);
        if(http){
            const std::wstring lines[][4]={
                {L"Query parameters",L"include          metadata",L"fields           id,updated_at",L""},
                {L"Request headers",L"Accept           application/json",L"Cache-Control    no-cache",L"User-Agent       PostmanRuntime/7.43"},
                {L"Body",L"This request has no body.",L"",L""},
                {L"Post-response",L"pm.test('HTTP 200', () => pm.response.to.have.status(200));",
                 L"pm.test('Resource ID', () => pm.expect(pm.response.json().id).to.eql("+to_wstring(1001+sel)+L"));",L"2 passed   /   0 failed"}};
            for(int k=0;k<4 && Y+80+k*24<split;++k)text(lines[tab][k],X+15,Y+51+k*24,A-30,k==3?green:k?ink:muted,c.mono_sm);
        }else{
            text(std::wstring(fields.key)+L"     "+object,X+15,Y+54,A*.51f,ink,c.mono_sm);
            text(std::wstring(fields.dimension)+L"     "+fields.groups[sel%4],X+15,Y+79,A*.51f,ink,c.mono_sm);
            text(metric(sel),X+A*.56f,Y+54,A*.4f,accent,c.mono_bold);
            text(env().cluster,X+A*.56f,Y+79,A*.4f,muted,c.mono_sm);
            if(split>Y+145)text(desk_.notes[sel],X+15,Y+109,A-30,muted,c.ui_sm);
        }
        std::deque<live_detail::ConsoleLine> output;
        format_report(sel,op,output);
        c.fill_rect(X+1,split+1,A-2,30,bar);
        text(http?L"Response    /    Body":git?s.tabs[tab]:L"Results",X+13,split+5,A*.6f,ink,c.ui_bold);
        if(http)text(L"200 OK     "+to_wstring(value(sel))+L" ms",X+A-183,split+5,176,green,c.mono_bold);
        float y=split+36;
        for(const auto& line:output){
            if(y+20>B)break;
            text(line.text,X+15,y,A-32,line.color,c.mono_sm);
            y+=20;
        }
    }else
    switch(layout){
    case Layout::waves: case Layout::logic: {
        const bool rf=scene_==Kind::spectrum;
        const int n=rf?1:layout==Layout::logic?8:scene_==Kind::latency?6:4;
        c.fill_rect(X,Y,A,D,bg);
        grid(X,Y,A,D,32.f);
        const float h=(rf?D*.55f:D)/n;
        for(int j=0;j<n;++j){
            const int i=sel/n*n+j;
            const float y=Y+h*j;
            const Color trace=j%2?0x58e1c4:accent;
            text(label(s,i),X+6,y+2,95,trace,c.mono_sm);
            text(metric(i),X+6,y+23,95,muted,c.mono_xs);
            if(!rf && layout!=Layout::logic) {
                chart(i,X+105,y+5,A-115,h-10,121,trace);
                hit(X,y,A,h,i);
                continue;
            }
            float last=y+h*.5f;
            for(int k=0;k<=320;++k){
                const float t=k*.12f+frame*.14f+tab+i*.16f;
                const unsigned tick=static_cast<unsigned>(k+frame+137*i);
                const unsigned noise=(tick*2654435761u)^(tick*tick*2246822519u);
                float v=.16f*std::sin(t*.43f)+.001f*(int(noise>>24)-128);
                if(rf) v=-.25f+.07f*std::sin(41*t)+.58f*std::pow(std::abs(std::sin(k*.048f+tab)),12.f);
                else if(layout==Layout::logic)v=(tick%317<5 && k<315)?-.23f:.23f;
                else if(tick%103<4) v+=.22f;
                float x=X+100+k*(A-106)/320, yy=y+h*(.52f-v*.84f);
                if(k)c.line(x-(A-106)/320,last,x,yy,trace,1.4f);
                last=yy;
            }
            hit(X,y,A,h,i);
        }
        if(rf){
            for(int j=0;j<24;++j)for(int k=0;k<72;++k){
                float p=std::abs(std::sin(k*.215f+tab));
                c.fill_rect(X+k*A/72,Y+h+j*D*.45f/24,A/72+1,D*.45f/24+1,p>.93f?0xffb836:0x16b9da,.12f+p*.42f+((k*17+j+frame)%7)*.06f);
            }
        }
        c.line(X+A*(.2f+sel*.025f),Y,X+A*(.2f+sel*.025f),B,accent);
        break;
    }
    case Layout::matrix: case Layout::sequence: {
        const bool sip=layout==Layout::sequence;
        const int cols=sip?4:12;
        const float w=(A-100)/cols,h=(D-38)/24;
        for(int j=0;j<cols;++j){
            float x=X+100+j*w;
            text(sip?label(s,j):relative_clock_hms((cols-1-j)*5),x+4,Y+4,w-5,accent,c.mono_sm);
            c.line(x,Y+34,x,B,edge);
        }
        for(int i=0;i<24;++i){
            float y=Y+34+i*h;
            text(sip?to_wstring(i*118+value(i))+L" ms":label(s,i),X+5,y,94,ink,c.mono_sm,h);
            if(sip){
                int from=(i+tab)%6;
                float x=X+100+std::min(from,5-from)*w, dir=from<3?1.f:-1.f;
                if(dir<0)x+=w;
                float z=x+dir*w;
                c.line(x,y+h-3,z,y+h-3,accent,1.5f);
                c.line(z,y+h-3,z-dir*8,y+h-9,accent,2);
                const wchar_t* verbs[]={L"INVITE",L"100 Trying",L"180 Ringing",L"200 OK",L"ACK",L"BYE"};
                text(verbs[i%6],std::min(x,z)+12,y,w-20,ink,c.mono_sm,h-3);
            }else for(int j=0;j<cols;++j){
                const int v=workspace_sample(i,cols-1-j);
                c.fill_rect(X+100+w*j,y,w-2,h-2,v>(scene_==Kind::vlans?85:700)?0xe77940:accent,.14f+std::min(1.f,v/(scene_==Kind::vlans?100.f:850.f))*.6f);
                text(to_wstring(v),X+108+w*j,y,w-9,ink,c.mono_sm,h);
            }
            hit(X,y,A,h,i);
        }
        break;
    }
    case Layout::network: case Layout::diagram: case Layout::schema: case Layout::map: case Layout::plan: {
        const bool map=layout==Layout::map, plan=layout==Layout::plan, schema=layout==Layout::schema;
        grid(X,Y,A,D,map?68.f:24.f);
        const float w=A/4,h=D/3;
        if(map)for(int k=0;k<24;++k){
            float x=X+k*A/24;
            c.line(x-110,Y,x+150,B,panel,10);
            c.line(X,Y+k*D/22,W,Y+k*D/22-120,panel,7);
        }
        auto pos=[&](int j){
            float x=X+w*(j%4+.5f),y=Y+h*(j/4+.5f);
            if(map || layout==Layout::network){x+=w*.18f*std::sin(j*4.f+tab);y+=h*.23f*std::cos(j*3.f+tab);}
            return D2D1::Point2F(x,y);
        };
        for(int j=1;j<12&&!plan;++j){
            auto a=pos(j%4?j-1:j-4),b=pos(j);
            if(layout==Layout::network)a=pos((j-1)/2);
            const bool active_edge = (page + j == sel) || (layout == Layout::network && page + (j - 1) / 2 == sel);
            Color col=active_edge?accent:muted;
            if(map||layout==Layout::network)c.line(a.x,a.y,b.x,b.y,col,map?4.f:(active_edge?2.6f:2.f));
            else{
                float mx=(a.x+b.x)*.5f;
                c.line(a.x,a.y,mx,a.y,col,2);c.line(mx,a.y,mx,b.y,col,2);c.line(mx,b.y,b.x,b.y,col,2);
            }
            if (active_edge && (pulse_.ttl > 0.0f || live_op_.active)) {
                const float t = std::fmod(net_packet_phase_ + j * 0.23f, 1.0f);
                const float px = a.x + (b.x - a.x) * t;
                const float py = a.y + (b.y - a.y) * t;
                c.circle(px, py, 4.5f, green);
            }
        }
        for(int j=0;j<12;++j){
            int i=page+j;auto p=pos(j);
            float bw=w*(plan?.96f:schema?.8f:.56f),bh=plan?h*.82f:schema?std::min(h*.85f,136.f):54.f;
            float x=p.x-bw/2,y=p.y-bh/2;
            if(layout==Layout::network||map){
                c.circle(p.x,y,16,panel,accent,2);c.circle(p.x,y,6,i==sel?accent:green);
                y+=20;
            }
            box(x,y,bw,bh);
            c.fill_rect(x,y,bw,3,i==sel?accent:green);
            text(label(s,i),x+8,y+5,bw-10,ink,c.ui_bold);
            text(metric(i),x+8,y+26,bw-10,muted,c.mono_sm);
            if(schema){
                const wchar_t* columns[]={L"PK  id          bigint",L"    created_at  timestamp",L"    status      varchar"};
                for(int k=0;k<3 && 68+k*19<bh;++k)text(columns[k],x+7,y+47+k*19,bw-12,k==0?accent:ink,c.mono_sm);
            }
            if(plan){
                c.draw_rect(x+4,y+4,bw-8,bh-8,muted,2);
                c.fill_rect(x+23,y+bh-6,34,7,bg);
                for(int k=0;k<5;++k)c.circle(x+20+k*(bw-40)/5,y+bh*.7f,5,k==tab?accent:edge);
            }
            hit(x,y,bw,bh,i);
        }
        break;
    }
    case Layout::editor: case Layout::diff: case Layout::json: case Layout::notebook: case Layout::document: {
        const auto code_color = [&](std::wstring_view ln, bool is_doc) -> Color {
            std::size_t p = 0;
            while (p < ln.size() && ln[p] == L' ') ++p;
            const auto t = ln.substr(p);
            if (t.empty()) return ink;
            if (is_doc) {
                if (t.starts_with(L"# ")) return accent;
                if (t.size() >= 2 && t[0] >= L'1' && t[0] <= L'9' && t[1] == L'.') return accent;
                return ink;
            }
            if (t.starts_with(L"//") || t.starts_with(L"--") || t.starts_with(L"# ")) return 0x739c68;
            if (t.starts_with(L"import ") || t.starts_with(L"from ") || t.starts_with(L"package ")) return 0xc59afe;
            if (t.starts_with(L"export ") || t.starts_with(L"class ") || t.starts_with(L"def ") ||
                t.starts_with(L"async ") || t.starts_with(L"suspend ") || t.starts_with(L"fun ") ||
                t.starts_with(L"SELECT") || t.starts_with(L"WITH ") || t.starts_with(L"CREATE ") ||
                t.starts_with(L"MERGE ") || t.starts_with(L"UPDATE ") || t.starts_with(L"ALTER ") ||
                t.starts_with(L"EXEC ") || t == L"GO") return accent;
            if (t.starts_with(L"if ") || t.starts_with(L"if(") || t.starts_with(L"for ") ||
                t.starts_with(L"return ") || t.starts_with(L"try") || t.starts_with(L"finally") ||
                t.starts_with(L"while ") || t.starts_with(L"with ")) return 0x7dd3fc;
            return ink;
        };
        if (layout == Layout::json) {
            // Interactive Postman workspace: live request header, Send button, dynamic JSON response
            const std::wstring endpoint = !postman_last_url_.empty() ? postman_last_url_
                : (L"/v2/" + std::wstring(s.objects[sel % 4]) + L"/" + to_wstring(1001 + sel));
            box(X, Y, A, D);
            c.fill_rect(X + 1, Y + 1, A - 2, 34, bar);
            text(L"GET   https://" + std::wstring(env().fqdn) + endpoint, X + 14, Y + 7, A - 230, accent, c.mono_bold);
            c.action_btn(X + A - 102, Y + 6, 88, 22, L"Send  ▶", green, HitKind::panel_action, 31);
            c.line(X, Y + 36, X + A, Y + 36, edge);
            const std::wstring status_line = L"200 OK   ·   " + to_wstring(value(sel)) + L" ms   ·   1.42 KB   ·   req #" + to_wstring(postman_req_seq_ + 1);
            text(status_line, X + 14, Y + 42, A - 28, green, c.mono_sm);
            c.line(X, Y + 66, X + A, Y + 66, edge);
            const std::vector<std::wstring> json_lines = {
                L"{",
                L"  \"request_id\": \"req-" + to_wstring(8400 + sel * 17 + postman_req_seq_) + L"\",",
                L"  \"endpoint\": \"" + endpoint + L"\",",
                L"  \"cluster\": \"" + std::wstring(env().cluster) + L"\",",
                L"  \"region\": \"" + std::wstring(env().region) + L"\",",
                L"  \"resource\": \"" + label(s, sel) + L"\",",
                L"  \"status\": \"healthy\",",
                L"  \"latency_ms\": " + to_wstring(value(sel)) + L",",
                L"  \"observed_at\": \"" + current_clock_hms() + L"\",",
                L"  \"checks\": {",
                L"    \"tls_verified\": true,",
                L"    \"cache_hit\": " + std::wstring((sel + postman_req_seq_) % 2 == 0 ? L"true" : L"false") + L",",
                L"    \"upstream_pool\": \"" + std::wstring(fields.groups[sel % 4]) + L"\"",
                L"  }",
                L"}",
            };
            for (int i = 0; i < static_cast<int>(json_lines.size()) && Y + 74 + i * 21 < B - 40; ++i) {
                text(to_wstring(i + 1), X + 10, Y + 74 + i * 21, 32, muted, c.mono_sm);
                const auto& jl = json_lines[static_cast<std::size_t>(i)];
                const Color jcol = jl.find(L"\"status\"") != std::wstring::npos ? green
                                 : (jl.find(L':') != std::wstring::npos ? accent : ink);
                text(jl, X + 48, Y + 74 + i * 21, A - 62, jcol, c.mono_md);
            }
            if (!workspace_activity_.empty() && B - (Y + 410) > 60) {
                const float ay = Y + 404;
                c.line(X, ay, X + A, ay, edge);
                text(L"Request History", X + 14, ay + 6, A - 28, muted, c.ui_bold);
                int idx_a = 0;
                for (auto it = workspace_activity_.rbegin(); it != workspace_activity_.rend() && ay + 30 + idx_a * 19 < B - 6; ++it, ++idx_a) {
                    text(*it, X + 14, ay + 30 + idx_a * 19, A - 28, ink, c.mono_xs);
                }
            }
            break;
        }
        const int cols=layout==Layout::diff?3:1;
        const float w=A/cols;
        const bool sql=scene_==Kind::sql, doc=layout==Layout::document, note=layout==Layout::notebook;
        auto& custom = editor_.custom_lines[static_cast<std::size_t>(std::clamp(sel, 0, 23))];
        const std::vector<std::wstring> generated = custom.empty() ? build_editor_lines(sel) : std::vector<std::wstring>{};
        const auto& src_lines = custom.empty() ? generated : custom;
        const int total_lines = static_cast<int>(src_lines.size());
        const bool blink = !console_open_ && !workspace_bar_focused_ && (!editor_.dirty || ((static_cast<int>(elapsed_ * 2.2f) % 2) == 0));
        const bool resolved = merge_resolved_[static_cast<std::size_t>(std::clamp(sel, 0, 23))];
        for(int j=0;j<cols;++j){
            float x=X+w*j;box(x,Y,w-2,D);
            const std::wstring hdr = cols==3
                ? (j==0 ? L"HEAD" : (j==1 ? (resolved ? L"Working tree  ✓ Resolved" : L"Working tree  (1 conflict)") : L"Incoming"))
                : (label(s,sel) + (editor_.dirty ? L"  ● modified" : L""));
            text(hdr,x+16,Y+6,cols==3 && j==1 ? w-160 : w-25, (cols==3 && j==1 && resolved) ? green : accent, c.mono_bold);
            if (cols == 3 && j == 1 && !resolved) {
                c.action_btn(x + w - 138, Y + 6, 126, 21, L"Accept Incoming ✓", green, HitKind::panel_action, 32);
            }
            c.line(x,Y+35,x+w,Y+35,edge);
            const float step_y = doc ? 32.f : 20.f;
            const bool show_out = !console_open_ && D > (doc ? 850.f : 574.f);
            const float code_h = show_out ? (doc ? 780.f : 492.f) : (D - 46.f);
            const int n = std::clamp(int(code_h / step_y), 1, std::max(1, total_lines));
            const int first = std::clamp(editor_.scroll_line, 0, std::max(0, total_lines - n));
            for(int k=0;k<n && first+k<total_lines;++k){
                const int i=first+k;
                const float y=Y+42+k*step_y;
                std::wstring line = src_lines[static_cast<std::size_t>(i)];
                if(cols==3 && i==5){
                    if (resolved) {
                        if (j != 0) line = L"    const cached = await ctx.cache.read(key, { allowStaleMs: 150 });";
                        c.fill_rect(x, y, w - 2, 20, green, j == 1 ? .18f : .08f);
                    } else {
                        c.fill_rect(x, y, w - 2, 20, j == 0 ? 0xce524b : (j == 2 ? green : 0xe2a768), .22f);
                        if (j == 2) line = L"    const cached = await ctx.cache.read(key, { allowStaleMs: 150 });";
                    }
                }
                const bool is_cur = (cols==1 || j==1) && (i == std::clamp(editor_.cursor_line, 0, std::max(0, total_lines - 1)));
                const bool lhov = c.hovered(x + 2.f, y, w - 6.f, step_y);
                const float ps = pulse_strength(0, i, -1);
                if (is_cur) c.fill_rect(x+2.f,y,w-6.f,step_y,accent,.13f);
                else if (lhov) c.fill_rect(x+2.f,y,w-6.f,step_y,accent,.06f);
                if (ps > 0.05f && is_cur) c.fill_rect(x+2.f,y,w-6.f,step_y,pulse_.color,0.22f * ps);

                text(note?L"In ["+to_wstring(i+1)+L"]":to_wstring(i+1),x+9,y,60,is_cur?accent:muted,c.mono_sm);
                const Color lcol = code_color(line, doc);
                auto* font = doc ? (lcol == accent ? c.ui_bold : c.ui_sm) : c.mono_md;
                if (is_cur) draw_completion(line, x+68, y, w-74, font);
                if (is_cur && blink) line += L"▏";
                text(line,x+68,y,w-74,lcol,font);
                c.add_hit(x+2.f, y, w-6.f, step_y, HitKind::select_editor_line, i, 0);
            }
            if(show_out){
                float y=Y+(doc?826:538);
                c.line(x, y - 4.f, x + w, y - 4.f, edge);
                const std::wstring out_hdr = note ? (L"Out [" + to_wstring(std::max(1, editor_.query_run_count + 1)) + L"]  ·  kernel idle")
                                           : (sql ? (L"Results (" + to_wstring(24 + editor_.query_run_count * 7) + L" rows)     Messages")
                                                  : (L"Output      Problems (0)      Activity"));
                text(out_hdr,x+12,y,w-20,accent,c.ui_bold);
                if (!workspace_activity_.empty() && !sql && !note) {
                    int row_a = 0;
                    for (auto it = workspace_activity_.rbegin(); it != workspace_activity_.rend() && y + 48 + row_a * 20 < D + Y; ++it, ++row_a) {
                        text(*it, x + 18, y + 26 + row_a * 20, w - 32, row_a == 0 ? green : ink, c.mono_sm);
                    }
                } else {
                    for(int i=0;i<12 && y+52+i*22<D+Y;++i){
                        text(label(s,page+i),x+18,y+26+i*22,w*.36f,ink,c.mono_sm);
                        c.fill_rect(x+w*.4f,y+32+i*22,std::min(100,value(page+i))*w*.005f,8,accent,.7f);
                    }
                }
            }
        }
        break;
    }
    case Layout::scripts: {
        const wchar_t* tasks[]={L"collect_hosts",L"prune_cache",L"sync_groups",L"export_csv"};
        const wchar_t* rules[]={L"*/15 * * * *",L"30 2 * * *",L"0 */4 * * *",L"15 6 * * 1-5"};
        const std::wstring task=tasks[sel%4], job=label(s,sel);
        const std::wstring pool=fields.groups[sel%4];
        box(X,Y,A,D);
        c.fill_rect(X+1,Y+1,A-2,32,bar);
        text(L"ops  /  jobs  /  "+job+L".py"+(editor_.dirty?L" ●":L"")+L"      •      "+pool+L"     /     "+metric(sel),X+14,Y+6,A-28,accent,c.mono_bold);
        if(tab==0){
            auto& custom = editor_.custom_lines[static_cast<std::size_t>(std::clamp(sel, 0, 23))];
            const std::vector<std::wstring> generated = custom.empty() ? build_editor_lines(sel) : std::vector<std::wstring>{};
            const auto& lines = custom.empty() ? generated : custom;
            const int total_lines = static_cast<int>(lines.size());
            const int n = std::clamp(int((D - 64.f) / 20.f), 1, std::max(1, total_lines));
            const int first = std::clamp(editor_.scroll_line, 0, std::max(0, total_lines - n));
            const bool blink = !console_open_ && !workspace_bar_focused_ && (!editor_.dirty || ((static_cast<int>(elapsed_ * 2.2f) % 2) == 0));
            for(int k=0;k<n && first+k<total_lines;++k){
                const int i = first + k;
                const float ly = Y + 40.f + k * 20.f;
                const bool is_cur = (i == std::clamp(editor_.cursor_line, 0, std::max(0, total_lines - 1)));
                const bool lhov = c.hovered(X + 2.f, ly, A - 4.f, 20.f);
                if (is_cur) c.fill_rect(X + 2.f, ly, A - 4.f, 20.f, accent, 0.13f);
                else if (lhov) c.fill_rect(X + 2.f, ly, A - 4.f, 20.f, accent, 0.06f);
                std::wstring ln = lines[static_cast<std::size_t>(i)];
                if (is_cur) draw_completion(ln, X+54, ly, A-68, c.mono_md);
                if (is_cur && blink) ln += L"▏";
                std::size_t p = 0; while (p < ln.size() && ln[p] == L' ') ++p;
                const std::wstring_view tr = std::wstring_view(ln).substr(p);
                const Color scol = tr.starts_with(L"#") ? 0x739c68
                                 : (tr.starts_with(L"import ") || tr.starts_with(L"from ") ? 0xc59afe
                                 : (tr.starts_with(L"def ") || tr.starts_with(L"async ") || tr.starts_with(L"if __name__") ? accent
                                 : (tr.starts_with(L"if ") || tr.starts_with(L"for ") || tr.starts_with(L"with ") || tr.starts_with(L"return ") ? 0x7dd3fc : ink)));
                text(to_wstring(i+1),X+14,ly,30,is_cur?accent:muted,c.mono_sm);
                text(ln,X+54,ly,A-68,scol,c.mono_md);
                c.add_hit(X + 2.f, ly, A - 4.f, 20.f, HitKind::select_editor_line, i, 0);
            }
        }else if(tab==3){
            int line=0;
            for(int k=0;k<value(sel) && 60+line*20<D;++k){
                const int age=120+k*900;
                const std::wstring messages[]={L"dispatch  "+task+L"   pool="+pool,L"processed "+to_wstring(86+(sel*39+k*73)%402)+L" rows",L"completed  exit_code=0",L""};
                for(int j=0;j<4 && 60+line*20<D;++j,++line){
                    if(j==3)continue;
                    text(relative_clock_hms(age-j)+L"   INFO   ["+job+L" #"+to_wstring(value(sel)-k)+L"]   "+messages[j],
                         X+14,Y+38+line*20,A-28,j==2?green:ink,c.mono_sm);
                }
            }
        }else{
            const bool schedule=tab==2;
            const wchar_t* headers[]={L"Job",L"Pool",schedule?L"Cron (UTC)":L"Last run",schedule?L"Handler":L"Duration",L"Runs",L"State"};
            const float pos[]={0,.21f,.36f,.54f,.76f,.87f,1};
            const int count=std::clamp(int((D-68)/25),1,24);
            const int first=std::clamp(sel-count/2,0,24-count);
            for(int j=-1;j<count;++j){
                const int i=first+std::max(j,0);
                const float y=Y+65+j*25;
                const std::wstring cells[]={label(s,i),fields.groups[i%4],schedule?rules[i%4]:relative_clock_hms(120+i*113),
                    schedule?tasks[i%4]:to_wstring(2+(i*31)%61)+L" s",to_wstring(value(i)),schedule?L"Enabled":L"Success"};
                if(j>=0 && i==sel)c.fill_rect(X,y,A,25,accent,.14f);
                for(int k=0;k<6;++k)text(j<0?headers[k]:cells[k],X+A*pos[k]+10,y,A*(pos[k+1]-pos[k])-14,j<0?muted:k==5?green:ink,c.mono_sm);
                c.line(X,y+25,X+A,y+25,edge);
                if(j>=0)hit(X,y,A,25,i);
            }
        }
        break;
    }
    case Layout::report: {
        // Region totals and the breakdown both use the same 24 ledger entries.
        std::array<int,4> totals{};
        int largest=1;
        for(int i=0;i<24;++i){
            totals[i%4]+=value(i);
            largest=std::max(largest,value(i));
        }
        const float w=A/4,top=std::min(110.f,D*.24f);
        const Color series[]={accent,green,0x9583e4,0xe2a768};
        for(int region=0;region<4;++region){
            const float x=X+w*region;
            box(x,Y,w-8,top-8);
            text(s.objects[region],x+13,Y+8,w-28,muted,c.ui_bold);
            text(to_wstring(totals[region])+L" EUR",x+13,Y+32,w-28,ink,c.mono_bold);
            c.fill_rect(x+12,Y+top-19,(w-32)*totals[region]/std::max(1,*std::max_element(totals.begin(),totals.end())),4,series[region]);
            c.add_hit(x,Y,w-8,top-8,HitKind::select_row,0,sel/4*4+region);
        }
        const float y=Y+top,h=B-y,split=X+A*.64f,barW=A*.59f/30;
        box(X,y,A*.64f-8,h);
        box(split,y,A*.36f-8,h);
        text(L"Sales by region    /    EUR",X+14,y+8,A*.6f,ink,c.ui_bold);
        text(std::wstring(s.objects[sel%4])+L"     /     Breakdown",split+14,y+8,A*.32f,ink,c.ui_bold);
        for(int i=0;i<24;++i){
            const float x=X+20+barW*(i+i/4),height=(h-94)*value(i)/largest;
            c.fill_rect(x,B-39-height,barW-3,height,series[i%4],i==sel?1.f:.73f);
            hit(x,y+40,barW-2,h-78,i);
            if(i%4==0)text(L"Batch "+to_wstring(i/4+1),x,B-34,barW*4,muted,c.mono_sm);
        }
        const float rh=(h-48)/6;
        for(int k=0;k<6;++k){
            const int i=sel%4+4*k;
            const float yy=y+39+k*rh;
            text(label(s,i),split+14,yy,A*.16f,ink,c.mono_sm,rh);
            text(to_wstring(value(i))+L" EUR",split+A*.18f,yy,A*.16f,series[i%4],c.mono_sm,rh);
            c.line(split+8,yy+rh, X+A-18,yy+rh,edge);
            hit(split+6,yy,A*.36f-22,rh,i);
        }
        break;
    }
    case Layout::assets: {
        const float w=A*.58f,rh=std::clamp((D-40)/24,23.f,36.f);
        const int n=std::clamp(int((D-40)/rh),1,24),first=std::clamp(sel-n/2,0,24-n);
        box(X,Y,w-8,D);
        box(X+w,Y,A-w,D);
        text(L"Hardware",X+14,Y+7,w*.42f,accent,c.ui_bold);
        text(L"Vendor",X+w*.45f,Y+7,w*.25f,muted,c.ui_bold);
        text(L"Cost / EUR",X+w*.76f,Y+7,w*.22f,muted,c.ui_bold);
        for(int j=0;j<n;++j){
            const int i=first+j;
            const float yy=Y+37+j*rh;
            if(i==sel)c.fill_rect(X,yy,w-8,rh,accent,.12f);
            text(label(s,i),X+14,yy,w*.42f,ink,c.ui_sm,rh);
            text(fields.groups[i%4],X+w*.45f,yy,w*.29f,muted,c.ui_sm,rh);
            text(to_wstring(value(i)),X+w*.76f,yy,w*.2f,green,c.mono_sm,rh);
            c.line(X,yy+rh,X+w-8,yy+rh,edge);
            hit(X,yy,w-8,rh,i);
        }
        const float x=X+w+18,ww=A-w-32;
        text(object,x,Y+12,ww,accent,c.mono_bold);
        const wchar_t* types[]={L"ThinkPad T14",L"UltraSharp U2422H",L"TS4 Thunderbolt",L"Galaxy Tab S9"};
        const std::wstring keys[]={L"Asset ID",L"Model",L"Vendor",L"Status",L"Cost",L"Assigned to",L"Notes"};
        const std::wstring values[]={to_wstring(1001+sel),types[sel%4],fields.groups[sel%4],fields.state,metric(sel),L"ops-"+to_wstring(101+sel),desk_.notes[sel]};
        for(int k=0;k<7;++k){
            const float yy=Y+52+k*34;
            text(keys[k],x,yy,ww*.38f,muted,c.ui_sm);
            text(values[k],x+ww*.38f,yy,ww*.62f,ink,c.mono_sm);
            c.line(x,yy+27,x+ww,yy+27,edge);
        }
        if(D>360)text(report_query(sel,0),x,Y+320,ww,muted,c.mono_xs);
        break;
    }
    case Layout::flow: {
        const bool jobs=scene_==Kind::gitlab, broker=scene_==Kind::queues;
        const auto lane=std::min(98.f,A*.13f);
        const float w=(A-lane)/4,h=(D-38)/6;
        for(int k=0;k<4;++k)text(s.objects[k],X+lane+k*w+9,Y+3,w-14,accent,c.mono_bold);
        for(int j=0;j<6;++j){
            const float y=Y+34+j*h;
            text((jobs?L"#":broker?L"Shard ":L"Batch ")+to_wstring((jobs?8140:1)+j),X+6,y,lane-8,muted,c.mono_sm,h);
            if(!broker)c.line(X+lane+w/2,y+h*.5f,X+A-w/2,y+h*.5f,edge,2);
            for(int k=0;k<4;++k){
                const int i=4*j+k;
                const float x=X+lane+k*w+6,bw=w-15;
                box(x,y+3,bw,h-7);
                c.circle(x+13,y+17,4,broker && value(i)>25?0xe2a768:green);
                text(label(s,i),x+25,y+6,bw*.54f,ink,c.ui_bold);
                text(to_wstring(value(i))+(jobs?L" s":broker?L" ready":L" rows"),x+bw*.59f,y+6,bw*.4f,accent,c.mono_sm);
                if(h>=59)text((jobs?L"runner  ":broker?L"vhost  ":L"schema  ")+std::wstring(fields.groups[k]),x+13,y+28,bw-21,muted,c.mono_sm);
                if(h>=83) {
                    if(broker)chart(i,x+13,y+53,bw-26,h-65,30,green);
                    else text(jobs?L"✓  passed     #"+to_wstring(1001+i):L"✓  committed     #"+to_wstring(1001+i),x+13,y+49,bw-24,green,c.mono_xs);
                }
                hit(x,y+3,bw,h-7,i);
            }
        }
        break;
    }
    case Layout::snapshots: case Layout::desktop: case Layout::sensors: case Layout::kanban: {
        const bool details=layout==Layout::snapshots, remote=layout==Layout::desktop, kanban=layout==Layout::kanban;
        if (kanban) {
            const wchar_t* stages[]={L"OPEN",L"IN PROGRESS",L"REVIEW",L"DONE"};
            const wchar_t* tickets[]={L"Migrate archive to S3",L"Upgrade edge firmware",L"Review VPN access",L"Audit DNS overrides",
                L"Move reporting DB",L"Refresh agent packages",L"Restore user profile",L"Verify overnight exports",
                L"Transfer CI runners",L"Update root certificates",L"Resolve printer queue",L"Review backup policy",
                L"Move VLAN gateways",L"Upgrade Redis nodes",L"Fix roaming profile",L"Check disk thresholds",
                L"Relocate build cache",L"Patch staging cluster",L"Reconcile DHCP leases",L"Validate export schema",
                L"Move audit log index",L"Update Office channel",L"Repair file mappings",L"Verify restore plan"};
            const float cw = A / 4.f;
            std::array<std::vector<int>, 4> cols_cards;
            std::wstring fl = active_filter_;
            for (wchar_t& ch : fl) ch = static_cast<wchar_t>(std::towlower(ch));
            const int base_page = (sel / 12) * 12;
            for (int k = 0; k < 12; ++k) {
                const int i = base_page + k;
                if (!fl.empty()) {
                    std::wstring hay = label(s, i) + L" " + tickets[i] + L" ops-" + to_wstring(480 + i);
                    for (wchar_t& ch : hay) ch = static_cast<wchar_t>(std::towlower(ch));
                    if (hay.find(fl) == std::wstring::npos) continue;
                }
                const int st = std::clamp(kanban_stage_[static_cast<std::size_t>(i)], 0, 3);
                cols_cards[static_cast<std::size_t>(st)].push_back(i);
            }
            for (int col = 0; col < 4; ++col) {
                const float cx = X + col * cw;
                const auto& items = cols_cards[static_cast<std::size_t>(col)];
                c.fill_rect(cx, Y, cw - 6, 26, bar);
                text(std::wstring(stages[col]) + L"  (" + to_wstring(items.size()) + L")", cx + 8, Y + 4, cw - 20, col == 3 ? green : accent, c.ui_bold);
                const float card_h = std::clamp((D - 36.f) / std::max<int>(3, static_cast<int>(items.size())), 84.f, 152.f);
                for (int r = 0; r < static_cast<int>(items.size()); ++r) {
                    const int i = items[static_cast<std::size_t>(r)];
                    const float cy = Y + 32.f + r * card_h;
                    if (cy + 58.f > B) break;
                    box(cx, cy, cw - 6, card_h - 6);
                    c.fill_rect(cx + 1, cy + 1, cw - 8, 3, col == 3 ? green : (i == sel ? accent : edge));
                    text(label(s, i), cx + 12, cy + 8, cw - 82, ink, c.ui_bold);
                    text(metric(i), cx + cw - 74, cy + 8, 60, muted, c.mono_xs);
                    text(tickets[i], cx + 12, cy + 32, cw - 24, ink, c.ui_sm);
                    text(L"OPS-" + to_wstring(480 + i), cx + 12, cy + card_h - 30, 84, muted, c.mono_sm);
                    if (i == sel) {
                        c.action_btn(cx + cw - 82, cy + card_h - 31, 68, 19, col == 3 ? L"Reopen" : L"Move →", col == 3 ? 0xe2a768 : green, HitKind::panel_action, 30);
                    }
                    hit(cx, cy, cw - 6, card_h - 6, i);
                }
            }
            break;
        }
        int cols=remote?3:4;
        int rows=remote?2:3;
        float w=A/cols,h=D/rows;
        for(int j=0;j<rows*cols;++j){
            int i=sel/(rows*cols)*(rows*cols)+j;
            float x=X+j%cols*w,y=Y+j/cols*h;
            box(x,y,w-6,h-6);
            if(details){
                c.fill_rect(x+1,y+1,w-8,29,bar);
                text(label(s,i)+L"  /  "+metric(i),x+10,y+4,w-24,accent,c.mono_bold);
                const wchar_t* storage[]={L"sftp",L"s3",L"local",L"s3"};
                text(std::wstring(storage[i%4])+L"   /   "+env().cluster,x+10,y+36,w-26,muted,c.mono_sm);
                for(int k=0;k<std::min(6,value(i)) && 91+18*k<h;++k)
                    text(L"#"+to_wstring(value(i)-k)+L"    "+to_wstring(120+13*i+7*k)+L" MiB    verified",x+10,y+59+18*k,w-26,ink,c.mono_xs);
                c.fill_rect(x+10,y+h-21,w-28,4,edge);
                c.fill_rect(x+10,y+h-21,(w-28)*std::min(1.f,value(i)/100.f),4,accent);
            }else if(remote){
                c.fill_rect(x+3,y+30,w-12,h-40,0x153554);
                text(label(s,i)+L"   •   "+metric(i),x+9,y+4,w-14,ink,c.mono_sm);
                float u=x+w*.09f,v=y+h*.22f;
                c.fill_rect(u,v,w*.76f,h*.58f,j%2?panel:0x122337);
                c.fill_rect(u,v,w*.76f,20,edge);
                for(int k=0;k<12 && k*15+44<h*.58f;++k)
                    text((j%2?L" ▸  ":L"PS >  ")+label(s,k)+L"     "+to_wstring(value(k)),u+6,v+22+15*k,w*.7f,j%2?ink:0x92dba7,c.mono_xs,15);
                c.fill_rect(x+3,y+h-24,w-12,14,0x141a24);
            }else{
                text(label(s,i),x+14,y+10,w-26,ink,c.ui_bold);
                text(metric(i),x+14,y+36,w-22,muted,c.mono_md);
                if(scene_==Kind::equipment){
                    text(fields.groups[i%4],x+14,y+60,w-26,muted,c.mono_sm);
                    const float bw=w-42;
                    c.draw_rect(x+15,y+h-40,bw,17,muted);
                    c.fill_rect(x+15+bw,y+h-35,4,7,muted);
                    c.fill_rect(x+18,y+h-37,(bw-6)*value(i)/100,11,value(i)<25?0xf3ae57:green);
                }else{
                    c.circle(x+w-28,y+20,5,green);
                    for(int k=0;k<32;++k){
                        const float sample=static_cast<float>(workspace_sample(i,31-k));
                        float size=std::max(0.f,h-86)*sample/std::max(100.f,sample);
                        c.fill_rect(x+12+k*(w-30)/32,y+h-24-size,(w-30)/32-1,size,j%2?green:accent,.78f);
                    }
                }
            }
            hit(x,y,w-6,h-6,i);
        }
        break;
    }
    case Layout::circuit: case Layout::racks: {
        const bool racks=layout==Layout::racks;
        grid(X,Y,A,D,32.f);
        float w=A/6,h=D/4;
        for(int i=0;i<24;++i){
            float x=X+(i%6+.5f)*w,y=Y+(i/6+.5f)*h;
            if(racks){
                float u=x-w*.26f,v=y-h*.38f;
                for(int k=0;k<14;++k){
                    c.line(u+k,v-k,u+k+w*.49f,v-k,muted,2);
                    c.line(u+w*.49f+k,v-k,u+w*.49f+k,v+h*.69f-k,edge,2);
                    c.fill_rect(u+3,v+2+k*h*.048f,w*.46f,h*.043f,0x28384a);
                    c.circle(u+10,v+5+k*h*.048f,2,k%5?green:accent);
                }
            }else{
                c.line(x-w/2,y,x+w/2,y,muted,2.f);
                if(i%3==0)c.line(x,y,x,y+h,accent,2.f);
                    c.fill_rect(x-23,y-18,46,36,panel);c.draw_rect(x-23,y-18,46,36,accent,2);
                    c.line(x-23,y+18,x+23,y-18,accent,2);
                    text(L"X"+to_wstring(101+i),x-18,y-45,65,muted,c.mono_sm);
            }
            text(label(s,i)+L"   "+(racks?to_wstring(value(i)):metric(i)),x-w*.44f,y+h*.32f,w*.9f,ink,c.mono_sm);
            hit(x-w*.46f,y-h*.46f,w*.92f,h*.92f,i);
        }
        break;
    }
    case Layout::sheet: case Layout::gantt: case Layout::table: case Layout::tree: case Layout::backup: {
        bool sheet=layout==Layout::sheet,gantt=layout==Layout::gantt,backup=layout==Layout::backup;
        float h=sheet||gantt?D:D*.68f;
        box(X,Y,A,h);
        float rowH=std::clamp((h-38)/24,18.f,32.f);
        std::vector<int> rows_idx;
        rows_idx.reserve(24);
        std::wstring fl = active_filter_;
        for (wchar_t& ch : fl) ch = static_cast<wchar_t>(std::towlower(ch));
        for (int i = 0; i < 24; ++i) {
            if (!fl.empty()) {
                std::wstring hay = label(s, i) + L" " + fields.groups[i % 4] + L" " + desk_.notes[static_cast<std::size_t>(i)];
                for (wchar_t& ch : hay) ch = static_cast<wchar_t>(std::towlower(ch));
                if (hay.find(fl) == std::wstring::npos) continue;
            }
            rows_idx.push_back(i);
        }
        if (rows_idx.empty()) for (int i = 0; i < 24; ++i) rows_idx.push_back(i);
        if (workspace_sort_mode_ == 1) {
            std::stable_sort(rows_idx.begin(), rows_idx.end(), [&](int a, int b) { return value(a) > value(b); });
        } else if (workspace_sort_mode_ == 2) {
            std::stable_sort(rows_idx.begin(), rows_idx.end(), [&](int a, int b) { return value(a) < value(b); });
        } else if (workspace_sort_mode_ == 3) {
            std::stable_sort(rows_idx.begin(), rows_idx.end(), [&](int a, int b) { return label(s, a) < label(s, b); });
        }
        const int total_r = static_cast<int>(rows_idx.size());
        const auto cur_it = std::find(rows_idx.begin(), rows_idx.end(), sel);
        const int cur_pos = (cur_it != rows_idx.end()) ? static_cast<int>(cur_it - rows_idx.begin()) : 0;
        int n = std::clamp(int((h - 38) / rowH), 1, total_r);
        int first = std::clamp(cur_pos - n / 2, 0, std::max(0, total_r - n));
        const bool leases=scene_==Kind::leases, imports=scene_==Kind::imports;
        const wchar_t* headers[]={L"#",fields.key,fields.dimension,s.metric,L"State",
            leases?L"Free":imports?L"Processed":L"Location",
            leases?L"Capacity":imports?L"Total":L"Reference",L"Notes"};
        const float offsets[]={0,.05f,.23f,.39f,.52f,.64f,.76f,.88f,1};
        c.fill_rect(X,Y,A,32,edge);
        for(int j=0;j<(gantt?4:backup?5:8);++j){
            float x=X+A*offsets[j];
            text(sheet?std::wstring(1,wchar_t('A'+j))+L"   "+headers[j]:std::wstring(headers[j]),x+4,Y+4,A*(offsets[j+1]-offsets[j])-6,ink,c.ui_bold);
            if(sheet)c.line(x,Y,x,Y+h,edge);
        }
        if (gantt) for (int week=0;week<8;++week) {
            float x=X+A*(.52f+week*.06f);
            text(L"W"+to_wstring(week+1),x+4,Y+5,A*.06f,ink,c.mono_sm);
            c.line(x,Y+32,x,Y+h,edge);
        }
        if (backup) text(L"Processing",X+A*.65f,Y+5,A*.3f,ink,c.ui_bold);
        for(int j=0;j<n;++j){
            int i=rows_idx[static_cast<std::size_t>(first+j)];float y=Y+34+j*rowH;
            if(i==sel||j%2)c.fill_rect(X,y,A,rowH,accent,i==sel?.16f:.035f);
            c.line(X,y+rowH,X+A,y+rowH,edge);
            std::wstring cells[]={to_wstring(i+1),label(s,i),fields.groups[i%4],to_wstring(value(i)),fields.state,env().cluster,L"ID-"+to_wstring(3709+i),L"—"};
            if(!desk_.notes[i].empty()) cells[7]=desk_.notes[i];
            if(backup && value(i)==100) cells[4]=L"Success";
            if(leases || imports){
                const int capacity=std::max(value(i),leases?253:1000+137*i);
                cells[5]=to_wstring(capacity-value(i));
                cells[6]=to_wstring(capacity);
                if(imports) cells[4]=value(i)?L"Pending":L"Complete";
            }
            for(int k=0;k<(gantt?4:backup?5:8);++k)text(cells[k],X+A*offsets[k]+5,y,A*(offsets[k+1]-offsets[k])-7,k==4?green:ink,c.ui_sm,rowH);
            if(gantt||backup){
                const float bx = X+A*(gantt?.52f+(i%9)*.031f:.65f);
                const float bw = A*(gantt?value(i)*.014f:value(i)*.0032f);
                c.fill_rect(bx,y+rowH*.24f,bw,rowH*.52f,i%2?green:accent);
                if (gantt && i == sel) {
                    c.action_btn(X + A - 56, y + 2, 50, std::max(15.f, rowH - 4), L"+1d ▸", green, HitKind::panel_action, 33);
                }
            }
            hit(X,y,A,rowH,i);
        }
        if (sheet) {
            long long sum_v = 0; int max_v = 0;
            for (int ri : rows_idx) { const int v = value(ri); sum_v += v; max_v = std::max(max_v, v); }
            const long long avg_v = rows_idx.empty() ? 0 : (sum_v / static_cast<long long>(rows_idx.size()));
            const float fy = Y + h - 26.f;
            c.fill_rect(X + 1, fy, A - 2, 25.f, bar);
            c.line(X, fy, X + A, fy, accent);
            text(L"Σ  SUM=" + to_wstring(sum_v) + L"   ·   AVG=" + to_wstring(avg_v) + L"   ·   MAX=" + to_wstring(max_v) + L"   (" + to_wstring(rows_idx.size()) + L" rows)",
                 X + 12, fy + 3, A - 24, green, c.mono_bold);
        }
        if(!sheet&&!gantt){
            float y=Y+h+8;
            box(X,y,A,B-y);
            text(label(s,sel)+L"    /    "+metric(sel),X+12,y+7,A-18,accent,c.ui_bold);
            if(layout==Layout::tree||scene_==Kind::events||scene_==Kind::hyperv||leases){
                const std::wstring details[]={label(s,sel),fields.groups[sel%4],to_wstring(value(sel)),fields.state,
                    leases?to_wstring(253-value(sel)):std::wstring(env().cluster),leases?L"253":L"ID-"+to_wstring(3709+sel)};
                const float split_x = (!workspace_activity_.empty() && A > 760) ? (X + A * 0.52f) : (X + A);
                for(int k=0;k<6 && y+56+k*22<=B;++k){
                    text(headers[k+1],X+22,y+34+k*22,138,muted,c.mono_sm);
                    text(details[k],X+165,y+34+k*22,split_x-X-180,ink,c.mono_sm);
                }
                if (!workspace_activity_.empty() && A > 760) {
                    c.line(split_x, y + 8, split_x, B - 8, edge);
                    text(L"Recent Events", split_x + 14, y + 7, A * 0.45f, muted, c.ui_bold);
                    int idx_a = 0;
                    for (auto it = workspace_activity_.rbegin(); it != workspace_activity_.rend() && y + 34 + idx_a * 20 <= B - 6; ++it, ++idx_a) {
                        text(*it, split_x + 14, y + 34 + idx_a * 20, X + A - split_x - 24, idx_a == 0 ? green : ink, c.mono_xs);
                    }
                }
            }else{
                grid(X+12,y+38,A-24,B-y-48,26);
                if(B-y>60) chart(sel,X+14,y+41,A-30,B-y-52,61,green);
            }
        }
        break;
    }
    }
    c.pop_clip();
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif
} // namespace bosskey::win
