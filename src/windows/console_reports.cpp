#include "bosskey/windows/workspaces.hpp"
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <numeric>

namespace bosskey::win {
using namespace live_detail;
namespace {
using Kind = boss_key::LiveSceneKind;
using Str = std::wstring;
using std::to_wstring;
#include "console_catalog.inc"

struct Target {
    Str name, base, group, id;
};

Target target_for(const Source& s, int row) {
    const int i = row % 4;
    const auto* ws = workspaces::lookup(s.kind);
    const Str base = ws ? ws->objects[i] : s.targets[i];
    Str name = base;
    if (ws) {
        if (s.dialect == Dialect::git) name = L"src/" + (row>=4?L"module"+to_wstring(row/4)+L"/":Str{}) + base;
        else name += L"-" + to_wstring(row+1);
    }
    Str group=s.groups[i];
    if (s.dialect==Dialect::switches) group=L"Gi1/0/"+to_wstring(row+1);
    return {name,base,group,to_wstring(1001+row)};
}

Str render_query(const Source& source, const Target& t, int operation) {
    const std::wstring_view pattern = operation == 0 ? source.inspect :
        queries[static_cast<int>(source.dialect)][operation-1];
    Str line;
    line.reserve(pattern.size()+48);
    for (std::size_t i=0; i<pattern.size(); ++i) {
        switch (pattern[i]) {
        case L'@': line += t.name; break;
        case L'#': line += t.group; break;
        case L'%':
            if (source.dialect == Dialect::git || source.kind == Kind::otel_tracing) line += L'%';
            else line += t.base;
            break;

        case L'~':
            if (i+1 == pattern.size()) { line += L'~'; break; }
            switch (pattern[i+1]) {
            case L't': line += source.table; ++i; break;
            case L'v': line += source.metric; ++i; break;
            case L'k': line += source.key; ++i; break;
            case L'd': line += source.dimension; ++i; break;
            case L'n': line += t.name==L"envoy-edge"?L"ingress":L"prod-core"; ++i; break;
            case L'i': line += t.id; ++i; break;
            case L'a': line += L'@'; ++i; break;
            default: line += L'~'; break;
            }
            break;
        default: line += pattern[i];
        }
    }
    return line;
}

Str fixed(double n) {
    wchar_t out[48]{};
    std::swprintf(out, std::size(out), L"%.2f",n);
    return out;
}

Str column(Str text, std::size_t width) {
    if (text.size() < width) text.resize(width,L' ');
    return text + L"  ";
}

Str hex_id(int n) {
    wchar_t out[24]{};
    std::swprintf(out,std::size(out),L"%08x",static_cast<unsigned>(n)*2654435761u);
    return out;
}

bool same_command(std::wstring_view lhs, std::wstring_view rhs) {
    return lhs.size() == rhs.size() && std::equal(lhs.begin(),lhs.end(),rhs.begin(),
        [](wchar_t a,wchar_t b){return std::towlower(a)==std::towlower(b);});
}
} // namespace

workspaces::ReportFields workspaces::report_fields(boss_key::LiveSceneKind scene) noexcept {
    const auto& source = sources[static_cast<int>(scene)-1];
    return {source.key, source.dimension, source.state, source.groups};
}

std::wstring LiveSceneSession::quick_console_command() const {
    if (!workspaces::lookup(scene_)) return expand_console_context(console_profile().quick_command);
    const auto& s = sources[static_cast<int>(scene_)-1];
    return expand_console_context(render_query(s,target_for(s,selected_row_[0]),0));
}

// Materialize only the current scene, once, when typing starts.
void LiveSceneSession::ensure_reports() {
    const auto* ws = workspaces::lookup(scene_);
    const int base = ws ? selected_row_[0]/4*4 : 0;
    if (!reports_.empty() && base==report_base_) return;
    reports_.clear();
    cmd_deck_.clear();
    cmd_deck_pos_=0;
    const auto& source = sources[static_cast<int>(scene_)-1];
    report_base_ = base;
    reports_.reserve(ws ? 52 : 48);
    for (int i=0; i<4; ++i) {
        const auto t = target_for(source,report_base_+i);
        for (int op=0; op<12; ++op)
            reports_.push_back(expand_console_context(render_query(source,t,op)));
    }
    if (ws) for (int i=0;i<4;++i) {
        const int row=report_base_+i;
        reports_.push_back(Str(ws->commands.back())+L" --target "+ws->objects[i]+L"-"+to_wstring(row+1));
    }
}

std::wstring LiveSceneSession::next_context_command_template() {
    ensure_reports();
    if (cmd_deck_pos_ >= cmd_deck_.size()) {
        // Shuffle related three-step investigations, keeping their internal order.
        constexpr int chains[][3] = {{1,0,2},{3,4,11},{5,6,7},{8,9,10}};
        const int previous = cmd_deck_.empty() ? -1 : cmd_deck_.back()/12;
        cmd_deck_.clear();
        cmd_deck_pos_ = 0;
        int last = previous;
        int order[] = {0,1,2,3};
        auto shuffle = [this](int (&a)[4]) {
            for (int i=3; i>0; --i) std::swap(a[i],a[std::min(i,next_rand_int(0,i))]);
        };
        shuffle(order);
        for (int pass=0; pass<4; ++pass) {
            int targets[] = {0,1,2,3};
            shuffle(targets);
            const int preferred = pass==0 && last<0 ? selected_row_[0]%4 : -1;
            if (preferred>=0) std::iter_swap(targets,std::find(std::begin(targets),std::end(targets),preferred));
            if (targets[0]==last) std::swap(targets[0],targets[1]);
            for (int target : targets) {
                const int chain=order[(target+pass)%4];
                for (int op : chains[chain]) {
                    // Run the scene action after inspecting history, then read the result back.
                    if (reports_.size()>48 && chain==3 && op==10) cmd_deck_.push_back(48+target);
                    cmd_deck_.push_back(target*12+op);
                }
                last=target;
            }
        }
    }
    return reports_[cmd_deck_[cmd_deck_pos_++]];
}

void LiveSceneSession::flush_report(std::size_t limit) {
    while (!pending_report_.empty() && limit--) {
        auto line = std::move(pending_report_.front());
        pending_report_.pop_front();
        const int scroll = console_scroll_;
        push_console_line(std::move(line.text),line.color);
        if (scroll>0) console_scroll_ = std::min(scroll+1,std::max(0,static_cast<int>(console_lines_.size())-console_visible_rows_));
    }
}

bool LiveSceneSession::run_report(std::wstring_view command) {
    ensure_reports();
    auto it=std::find_if(reports_.begin(),reports_.end(),[&](const auto& c){return same_command(c,command);});
    if (it==reports_.end()) {
        // Commands recalled from history may reference a different four-row group.
        const auto* ws=workspaces::lookup(scene_);
        if (!ws || command.size()<10) return false;
        const auto& source=sources[static_cast<int>(scene_)-1];
        for(int candidate=0;candidate<24;++candidate) {
            if(candidate/4==report_base_/4)continue;
            const auto target=target_for(source,candidate);
            if (command.find(L"--target ")!=Str::npos &&
                same_command(Str(ws->commands.back())+L" --target "+target.base+L"-"+to_wstring(candidate+1),command)) {
                selected_row_[0]=candidate;
                workspace_command(ws->commands.back());
                return true;
            }
            if (command.find(target.name)==Str::npos && command.find(target.id)==Str::npos &&
                command.find(target.group)==Str::npos) continue;
            for(int op=0;op<12;++op) {
                if(!same_command(expand_console_context(render_query(source,target,op)),command))continue;
                selected_row_[0]=candidate;
                ensure_reports();
                return run_report(command);
            }
        }
        return false;
    }
    const int id = static_cast<int>(it-reports_.begin());
    if (id>=48) {
        const auto& ws=*workspaces::lookup(scene_);
        selected_row_[0]=report_base_+id-48;
        workspace_command(ws.commands.back());
        return true;
    }
    const int op=id%12, index=id/12, row=report_base_+index;
    const auto name=target_for(sources[static_cast<int>(scene_)-1],row).name;
    if (const auto* ws = workspaces::lookup(scene_)) {
        selected_row_[0]=row;
        editor_.cursor_line = 2;
        editor_.scroll_line = 0;
        // Keep current tab stable instead of jumping tabs erratically; record real activity and pulse the target item.
        push_workspace_activity(workspaces::label(*ws, row) + L" · " + std::wstring(ws->metric) + L"=" + to_wstring(workspace_value(row)));
        trigger_visual_pulse(0, row, -1, ws->profile.accent,
                             workspaces::label(*ws, row) + L" · " + to_wstring(workspace_value(row)) + L" " + ws->metric);
    }
    // Read-only reports produce realistic observable telemetry/logs/counters on the live canvas
    // without launching mutating jobs or breaking read-only inspection invariants.
    switch (scene_) {
    case Kind::tmux_sre:
        active_pane_ = (op == 0 || op == 1 || op == 5) ? 1 : ((op == 2 || op == 11) ? 2 : ((op == 4 || op == 6) ? 3 : 0));
        for (std::size_t i=0;i<pods_.size();++i)
            if (pods_[i].name.starts_with(name)) {selected_row_[1]=static_cast<int>(i); break;}
        selected_row_[0] = (index + op) % std::max<int>(1, static_cast<int>(procs_.size()));
        cpu_cores_[static_cast<std::size_t>((index * 5 + op) % 24)] =
            std::clamp(cpu_cores_[static_cast<std::size_t>((index * 5 + op) % 24)] + 4.5f, 18.0f, 94.0f);
        push_custom_log(L"kubelet[2184]", L"INFO", kSky, L"probe " + name + L" status=Ready rtt=" + to_wstring(2 + (op % 7)) + L"ms");
        trigger_visual_pulse(active_pane_, selected_row_[static_cast<std::size_t>(active_pane_)], -1, kCyan, L"sre: " + name);
        break;
    case Kind::wireshark_dpi:
        active_filter_=name;
        selected_row_[0]=0;
        scroll_offset_[0]=0;
        tree_expanded_[static_cast<std::size_t>(op % 4)] = true;
        push_live_packet();
        push_live_packet();
        trigger_visual_pulse(0, 0, -1, kSky, L"capture filter: " + name);
        break;
    case Kind::noc_grafana:
        if (op==1 || op==3) timeframe_idx_=0;
        else if (op==2 || op==11) timeframe_idx_=2;
        else if (op==4 || op==5) timeframe_idx_=3;
        else timeframe_idx_=1;
        selected_node_ = (index * 7 + op) % 36;
        active_pane_ = (op % 2);
        node_loads_[static_cast<std::size_t>(selected_node_)] =
            std::clamp(node_loads_[static_cast<std::size_t>(selected_node_)] + ((op % 2) ? 3.8f : -2.6f), 14.0f, 92.0f);
        push_custom_log(L"prometheus", L"INFO", kCyan, L"PromQL query target=" + name + L" eval=" + to_wstring(8 + op) + L"ms");
        trigger_visual_pulse(active_pane_, -1, selected_node_, kCyan, L"promql: " + name);
        break;
    case Kind::proxmox_ceph: {
        constexpr int vm_rows[]={2,3,4,7};
        selected_row_[0]=vm_rows[index];
        if (op == 6 || op == 7) active_tab_ = 6;
        else if (op == 8 || op == 9) active_tab_ = 7;
        active_pane_ = 1;
        pve_tasks_.insert(pve_tasks_.begin(), PveTaskEntry{
            current_clock_hms(), L"pve-0" + to_wstring(1 + (index % 3)), L"root@pam",
            op % 2 ? L"qmstatus" : L"pvesh-get", name, L"OK", kGreen
        });
        if (pve_tasks_.size() > 10) pve_tasks_.pop_back();
        trigger_visual_pulse(2, 0, -1, kCyan, L"pve: " + name);
        break;
    }
    case Kind::siem_soc:
        active_filter_=name;
        selected_row_[0]=0;
        scroll_offset_[0]=0;
        active_pane_ = (op % 3);
        if (!nft_rules_.empty()) {
            const std::size_t ri = static_cast<std::size_t>(op) % nft_rules_.size();
            nft_rules_[ri].packets += static_cast<std::uint64_t>(12 + op * 7);
            nft_rules_[ri].bytes += static_cast<std::uint64_t>((12 + op * 7) * 94);
        }
        push_custom_log(L"suricata", L"INFO", kAmber, L"KQL query severity=" + name + L" matched=" + to_wstring(4 + op));
        trigger_visual_pulse(active_pane_, 0, -1, kAmber, L"kql: severity=" + name);
        break;
    case Kind::bgp_topology:
        selected_node_ = (index + (op % 2) * 4) % 8;
        selected_row_[1] = (index + op) % 8;
        active_pane_ = (op % 3 == 2) ? 1 : 0;
        push_custom_log(L"bird2[892]", L"INFO", kCyan, L"RIB lookup peer=" + name + L" routes=" + to_wstring(938400 + op * 13));
        trigger_visual_pulse(active_pane_, selected_row_[1], selected_node_, kCyan, L"bgp: " + name);
        break;
    case Kind::postgres_kafka:
        selected_row_[1]=index;
        selected_row_[2]=(index + op) % std::max<int>(1, static_cast<int>(sql_queries_.size()));
        active_pane_ = (op % 2 == 0) ? 2 : 1;
        wal_lsn_ += static_cast<std::uint64_t>(4096 + op * 512);
        if (!sql_queries_.empty()) {
            auto& q = sql_queries_[static_cast<std::size_t>(selected_row_[2])];
            q.ms = std::clamp(q.ms + ((op % 2) ? 1.4f : -0.9f), 1.2f, 890.0f);
        }
        kafka_lags_[static_cast<std::size_t>(index % 8)] =
            std::max(0.0f, kafka_lags_[static_cast<std::size_t>(index % 8)] + ((op % 2) ? -14.0f : 9.0f));
        trigger_visual_pulse(active_pane_, selected_row_[static_cast<std::size_t>(active_pane_)], -1, kSky, L"dbm: " + name);
        break;
    case Kind::perf_flamegraph:
        handle_scene_action(15,index);
        active_pane_ = 0;
        push_custom_log(L"strace", L"INFO", kOrange, L"sample " + name + L" cycles=" + to_wstring(18400 + op * 612) + L" @ 999Hz");
        trigger_visual_pulse(0, index, -1, kOrange, L"perf: " + name);
        break;
    case Kind::argocd_gitops:
        if (op == 0) active_tab_ = 1;
        else if (op == 3) active_tab_ = 2;
        selected_node_ = (index * 3 + (op % 3)) % 12;
        active_pane_ = 1;
        push_custom_log(L"argocd-ctrl", L"INFO", kCyan, L"inspected " + name + L" rev=" + to_wstring(argocd_rev_) + L" health=Healthy");
        trigger_visual_pulse(0, -1, selected_node_, kCyan, L"argocd: " + name);
        break;
    case Kind::ceph_nvme_san:
        selected_node_ = (index * 6 + (op % 6)) % 24;
        active_pane_ = (op % 3 == 2) ? 3 : 0;
        osd_iops_[static_cast<std::size_t>(selected_node_)] =
            std::clamp(osd_iops_[static_cast<std::size_t>(selected_node_)] + ((op % 2) ? 2.4f : -1.5f), 8.0f, 54.0f);
        push_custom_log(L"ceph-mgr", L"INFO", kCyan, L"SMART/OSD check osd." + to_wstring(selected_node_) + L" iops=" + to_wstring(static_cast<int>(osd_iops_[static_cast<std::size_t>(selected_node_)])) + L"k");
        trigger_visual_pulse(active_pane_, -1, selected_node_, kCyan, L"ceph: osd." + std::to_wstring(selected_node_));
        break;
    case Kind::dns_anycast:
        selected_node_ = (index * 2 + (op % 2)) % 8;
        selected_row_[1] = (index == 0) ? 2 : ((index + op) % 10);
        active_pane_ = (op % 2);
        dns_qps_[static_cast<std::size_t>(selected_node_)] =
            std::clamp(dns_qps_[static_cast<std::size_t>(selected_node_)] + 2.5f, 12.0f, 96.0f);
        push_custom_log(L"dnstap", L"NOERR", kGreen, L"PoP#" + to_wstring(selected_node_ + 1) + L" query " + name + L" 0." + to_wstring(24 + op * 3) + L"ms");
        trigger_visual_pulse(active_pane_, selected_row_[1], selected_node_, kGreen, L"dns: " + name);
        break;
    case Kind::terraform_ansible:
        selected_node_ = (index + (op % 3)) % 6;
        selected_row_[1] = op % 7;
        active_pane_ = (op % 2);
        push_custom_log(L"terraform", L"INFO", kCyan, L"state read module." + name + L" drift=0");
        trigger_visual_pulse(active_pane_, selected_row_[1], selected_node_, kCyan, L"tf: module." + name);
        break;
    case Kind::otel_tracing:
        selected_node_ = (index + (op % 4)) % 7;
        otel_trace_idx_ = (index + op / 3) % 4;
        selected_row_[1] = op % 4;
        ++otel_trace_seq_;
        active_pane_ = 1;
        trigger_visual_pulse(1, selected_row_[1], selected_node_, kCyan, L"otel: " + name);
        break;
    case Kind::vault_pki_hsm:
        selected_row_[0] = (index + (op % 2) * 4) % std::max<int>(1, static_cast<int>(certs_.size()));
        active_pane_ = (op % 2);
        push_custom_log(L"vault[1604]", L"AUDIT", kAmber, L"READ pki_int/roles/" + name + L" status=200");
        trigger_visual_pulse(active_pane_, selected_row_[0], -1, kAmber, L"vault: role=" + name);
        break;
    case Kind::ebpf_xdp_ddos:
        selected_row_[2] = (index + (op % 3)) % 6;
        xdp_show_map_dump_ = (op % 2 == 0);
        xdp_selected_queue_ = (index * 4 + op) % 16;
        xdp_pass_pkts_ += static_cast<std::uint64_t>(4200 + op * 310);
        xdp_drop_pkts_ += static_cast<std::uint64_t>(840 + op * 95);
        rss_queues_[static_cast<std::size_t>(xdp_selected_queue_)] =
            std::clamp(rss_queues_[static_cast<std::size_t>(xdp_selected_queue_)] + ((op % 2) ? 6.5f : -4.0f), 12.0f, 96.0f);
        active_pane_ = 2;
        trigger_visual_pulse(2, selected_row_[2], -1, kCyan, L"xdp: queue " + name);
        break;
    case Kind::bmc_ipmi_rack:
        selected_node_ = (index * 4 + (op % 4)) % 16;
        active_pane_ = 1;
        rack_temps_[static_cast<std::size_t>(selected_node_)] =
            std::clamp(rack_temps_[static_cast<std::size_t>(selected_node_)] + ((op % 2) ? 0.6f : -0.4f), 26.0f, 52.0f);
        push_custom_log(L"ttyS1", L"IPMI ", kGreen, L"SDR read " + name + L" temp=" + to_wstring(static_cast<int>(rack_temps_[static_cast<std::size_t>(selected_node_)])) + L"C OK");
        trigger_visual_pulse(1, -1, selected_node_, kGreen, L"bmc: " + name);
        break;
    default: break;
    }
    format_report(row,op,pending_report_);
    report_delay_ = 0.f;
    flush_report(pending_report_.size()<=4 ? 4 : 3);
    return true;
}

// Inspection panes and the command line render the same snapshot. Formatting
// into a caller-owned buffer cannot move selection or drain the live console.
std::wstring LiveSceneSession::report_query(int row,int op) const {
    const auto& source=sources[static_cast<int>(scene_)-1];
    return expand_console_context(render_query(source,target_for(source,row),op));
}

void LiveSceneSession::format_report(int row,int op,std::deque<ConsoleLine>& output) const {
    const int index=row%4;
    const auto& s=sources[static_cast<int>(scene_)-1];
    const auto t=target_for(s,row);
    const auto d=s.dialect;
    const Str key=s.key, metric=s.metric, dim=s.dimension, state=s.state, name=t.name;
    auto emit=[&](Str line,std::uint32_t color=kTextNormal) {
        if (output.size()<64) output.push_back({std::move(line),color});
    };

    // The newest observation is shared with the visible model.
    int reading = workspace_value(row);
    switch (scene_) {
    case Kind::tmux_sre: reading = 100+static_cast<int>(cpu_cores_[index]*10); break;
    case Kind::wireshark_dpi: reading = packets_.empty()?64:packets_.back().length; break;
    case Kind::noc_grafana: reading = static_cast<int>(series_lat_p99_.back())+index; break;
    case Kind::proxmox_ceph: reading = static_cast<int>(node_loads_[index]); break;
    case Kind::siem_soc:
        reading = static_cast<int>(std::count_if(ids_events_.begin(),ids_events_.end(),
            [&](const auto& event){return event.severity.starts_with(name);}));
        break;
    case Kind::bgp_topology: reading = index==0 ? (bgp_flapping_?0:938412) : index==1?937885:212+index; break;
    case Kind::postgres_kafka: reading = static_cast<int>(wal_lag_bytes_)+index*1024; break;
    case Kind::perf_flamegraph: reading = 2418+index*137; break;
    case Kind::argocd_gitops: reading = argocd_rev_; break;
    case Kind::ceph_nvme_san: reading = 54+index*7; break;
    case Kind::dns_anycast: reading = static_cast<int>(dns_qps_[index]); break;
    case Kind::terraform_ansible: reading = 2+index+(tf_applied_once_?1:0); break;
    case Kind::otel_tracing: reading = 9+index*23+otel_trace_idx_; break;
    case Kind::vault_pki_hsm: reading = 24*(index+1); break;
    case Kind::ebpf_xdp_ddos: reading = static_cast<int>(xdp_pass_pkts_/16%100000000)+index; break;
    case Kind::bmc_ipmi_rack: reading = static_cast<int>(rack_temps_[index]); break;
    default: break;
    }
    const Str value=to_wstring(reading);
    const int seed = static_cast<int>(scene_)*101+row*17+env_idx_;
    const Str hash = hex_id(seed);
    const Str now = current_clock_hms();
    const bool prom = d==Dialect::prom;
    const bool api = d==Dialect::api;
    const bool capture = d==Dialect::capture || d==Dialect::sip;
    const bool sql = d==Dialect::sql || d==Dialect::tsql;
    const bool csv = d==Dialect::shell;
    const bool raw = csv || capture || d==Dialect::jq || d==Dialect::ps;
    const int n=prom?15:12+seed%13;
    std::array<int,24> values{};
    std::array<Str,24> stamps{};
    for(int i=0;i<n;++i) {
        const int ago=n-1-i;
        const int delta=ago==0 ? 0 : ((seed+i*13)%11)-5;
        int v = reading+delta;
        if (scene_==Kind::veeam || scene_==Kind::argocd_gitops || scene_==Kind::ebpf_xdp_ddos)
            v=reading-ago*(scene_==Kind::ebpf_xdp_ddos?463:1);
        if (scene_!=Kind::spectrum) v=std::max(0,v);
        if (metric.ends_with(L"pct")) v=std::min(v,100);
        values[i]=workspaces::lookup(scene_) ? workspace_sample(row,ago) : ago?v:reading;
        stamps[i]=relative_clock_hms(ago*(prom?60:5));
    }
    const auto [lo,hi] = std::minmax_element(values.begin(),values.begin()+n);
    const int total=std::accumulate(values.begin(),values.begin()+n,0);
    const Str mean=fixed(static_cast<double>(total)/n);
    const Str minval=to_wstring(*lo), maxval=to_wstring(*hi);
    auto header=[&](Str line){emit(std::move(line),kSky);};
    auto json=[&] {
        emit(L"{");
        emit(L"  \""+key+L"\": \""+name+L"\",",kCyan);
        emit(L"  \""+dim+L"\": \""+t.group+L"\",");
        emit(L"  \""+metric+L"\": "+value+L",",kGreen);
        emit(L"  \"observed_at\": \""+now+L"\",");
        emit(L"  \"status\": \""+state+L"\"");
        emit(L"}");
    };
    if (api && op!=0) {
        header(L"HTTP/1.1 200 OK");
        emit(L"X-Request-ID: "+hash+L"-"+hex_id(seed+1),kTextMuted);
        if (op==8) { emit(L"X-Total-Count: "+to_wstring(n)); return; }
        emit(op==7?L"Content-Type: text/csv":L"Content-Type: application/json",kTextMuted);
        emit(L"");
    }

    if (d==Dialect::ros) {
        switch(op) {
        case 0:
            header(L"                       name: "+name);
            emit(L"      rx-packets-per-second: "+to_wstring(reading*2));
            emit(L"         rx-bits-per-second: "+value+L"kbps",kGreen);
            emit(L"      tx-packets-per-second: "+to_wstring(reading+5));
            emit(L"         tx-bits-per-second: "+to_wstring(reading/2)+L"kbps");
            emit(L"  tx-queue-drops-per-second: 0");
            break;
        case 1: case 2: case 7:
            if(op!=7) header(L"Flags: D - dynamic, X - disabled, R - running, S - slave");
            emit(to_wstring(row)+L" R  name=\""+name+L"\" type="+t.group+L" mtu=1500 actual-mtu=1500");
            if(op!=2) emit(L"     last-link-up-time="+current_date_iso()+L" "+stamps[0]+L" link-downs=0");
            break;
        case 3: case 4:
            header(L"  NAME                  RX-BYTE      TX-BYTE     RX-DROP    TX-DROP");
            emit(L"  "+column(name,20)+column(to_wstring(reading*8192),11)+to_wstring(reading*4096)+L"          0          0");
            break;
        case 5: emit(L" 0  10.42."+to_wstring(row)+L".1/24    10.42."+to_wstring(row)+L".0    "+name); break;
        case 6: emit(L".id=*"+to_wstring(row)+L";disabled=false;mtu=1500;name="+name+L";running=true;type="+t.group); break;
        case 8: emit(L"1"); break;
        case 9: emit(L"1500"); break;
        case 10: emit(L"true",kGreen); break;
        case 11:
            emit(stamps[0]+L" interface,info "+name+L" link down",kAmber);
            emit(stamps[1]+L" interface,info "+name+L" link up (speed 1G, full duplex)",kGreen);
            break;
        }
        return;
    }
    if (d==Dialect::router || d==Dialect::switches) {
        const Str asn=index==0?L"174":index==1?L"3356":env().asn;
        const Str peer=L"BGP neighbor is "+name+L", remote AS "+asn+L", external link";
        const Str link=t.group+L" is up, line protocol is up (connected)";
        const Str bgp=L"  BGP state = "+Str(reading?L"Established, up for 3d12h":L"Idle");
        if (d==Dialect::router) {
            const Str lines[]={peer,name+L"   4  "+asn+L"  287411  281031    0    0  3d12h  "+value,bgp,
                L"Routing entry for "+name+L"/32, directly connected via eth"+to_wstring(index),
                L"Message statistics:    Sent     Rcvd",L"  Prefixes Current:    122      "+value,
                L"  BGP version 4, remote router ID "+name,L"  Last read 00:00:07, last write 00:00:02",
                L"  Hold time is 90, keepalive interval is 30 seconds",peer,L"  Neighbor uptime: 3d12h",
                now+L" BGP: neighbor "+name+(reading?L" Up":L" Down")};
            header(lines[op]);
            if(!op) { emit(bgp); emit(lines[6]); emit(lines[7]); emit(lines[8]); emit(lines[4]); }
            if(!op || op==4){emit(L"    Opens                  1        1"); emit(L"    Updates              421    18300"); emit(L"    Keepalives         12114    12093");}
            if(!op) emit(lines[5]);
        } else {
            const Str lines[]={L"Device ID: "+name,t.group+L"    up    up    "+name,link,
                t.group+L"  "+value+L" frames received",L"  5 minute input rate "+to_wstring(reading*8)+L" bits/sec",
                L"Name: "+t.group+L"   Switchport: Enabled",L"interface "+t.group,L"  MTU 1500 bytes, BW 1000000 Kbit/sec",
                L"  0 input errors, 0 CRC, 0 frame, 0 overrun",L"  120   0a11.0b22.33"+to_wstring(10+row)+L"   DYNAMIC   "+t.group,
                t.group+L"   "+name+L"   connected   120   a-full   a-1000",now+L" LINK: "+name+L" changed state to up"};
            header(lines[op]);
            if(!op){emit(L"Platform: "+t.base);emit(L"Interface: "+t.group+L", Port ID: Gi0/1");emit(L"Holdtime: 146 sec");}
            if(op==6){emit(L" description "+name);emit(L" switchport access vlan 120");emit(L" switchport mode access");emit(L"end");}
        }
        return;
    }
    if (prom) {
        const Str labels=L"{service=\""+name+L"\", route=\""+t.group+L"\"}";
        if(op==1 || op==3) {
            header(L"http_request_duration_ms"+labels);
            for(int i=op==1?n-5:0;i<n;++i)emit(stamps[i]+L"    "+to_wstring(values[i]));
        } else {
            const Str results[]={maxval,L"",value,L"",mean,maxval,minval,maxval,to_wstring(n),to_wstring(total),value,to_wstring(reading-values[0])};
            emit(labels+L"  "+results[op]+L"  @["+now+L"]",kGreen);
        }
        return;
    }
    if (d==Dialect::git) {
        const Str author[]={L"Anna K.",L"Mark D.",L"Alex P.",L"Sam R."};
        const Str msg[]={L"Handle missing keys",L"Refactor result mapping",L"Update fixtures",L"Remove duplicate writes",
                         L"Add regression test",L"Normalize identifiers",L"Limit pending requests",L"Return early on empty input"};
        switch(op) {
        case 0:
            if(scene_==Kind::vscode) {
                header(L"> workspace@1.0.0 test");emit(L"> jest --runInBand --testPathPattern="+t.group);
                emit(L" PASS  src/"+t.group+L".test.ts",kGreen);
                for(const auto& test:msg)emit(L"   ✓ "+test+L" ("+to_wstring(index+2)+L" ms)");
                emit(L"Test Suites: 1 passed, 1 total",kGreen);emit(L"Tests:       8 passed, 8 total");
            } else if(scene_==Kind::idea){
                emit(L"> Task :app:compileKotlin UP-TO-DATE",kTextMuted);emit(L"> Task :app:compileTestKotlin");
                emit(L"> Task :app:test"); emit(L"BUILD SUCCESSFUL in 3s",kGreen);emit(L"3 actionable tasks: 2 executed, 1 up-to-date");
            } else {
                header(L"diff --git a/"+name+L" b/"+name);emit(L"index "+hash+L".."+hex_id(seed+1)+L" 100644");
                emit(L"--- a/"+name);emit(L"+++ b/"+name);emit(L"@@ -1,3 +1,3 @@",kCyan);
                emit(L"-    const item = await cache.get(id);",kRed); emit(L"+    const item = await cache.read(id);",kGreen);
            }
            break;
        case 1: case 3: case 7:
            for(int i=0;i<(op==1?12:8);++i){
                const auto rev=hex_id(seed-i);
                if(op==7) emit(rev+L","+current_date_iso()+L","+author[i%4]);
                else emit(rev+(op==1?L" "+current_date_iso()+L" "+stamps[n-i-1]+L" +0200 ":L" ")+msg[(i+index)%8],i==0?kAmber:kTextNormal);
            }
            break;
        case 2:
            if(scene_==Kind::idea){emit(L"package com.example");emit(L"");emit(L"class "+t.group+L"(private val store: Store) {");emit(L"    suspend fun resolve(id: Long) = store.find(id)");emit(L"}");}
            else {emit(L"import { store } from './storage';");emit(L"");emit(L"export async function load(id: string) {");emit(L"    return await store.find(id);");emit(L"}");}
            break;
        case 4: emit(L" "+name+L" | 4 +++-");emit(L" 1 file changed, 3 insertions(+), 1 deletion(-)");break;
        case 5: for(int i=0;i<4;++i)emit(L"    "+to_wstring(6-i)+L"   "+author[i]);break;
        case 6: emit(L"100644 blob "+hash+hex_id(seed+1)+hex_id(seed+2)+hex_id(seed+3)+hex_id(seed+4)+L"   "+to_wstring(reading*32)+L"  "+name);break;
        case 8: emit(L"18");break;
        case 9: emit(L"3    1    "+name);break;
        case 10: emit(scene_==Kind::merge?to_wstring(28+index):value);break;
        case 11: break; // git diff --check is silent for clean whitespace.
        }
        return;
    }
    if (d==Dialect::wiki || d==Dialect::jira) {
        const bool wiki=d==Dialect::wiki;
        header(wiki?L"SPACE   PAGE                         REV   MODIFIED":L"KEY        PRIORITY  ASSIGNEE    STATUS         SUMMARY");
        const Str topics[]={L"Review",L"Schedule",L"Checklist",L"Notes",L"Dependencies",L"Validation"};
        const int count=1+(seed+op*5)%6;
        for(int i=0;i<count;++i){
            const Str title=name+L" / "+topics[(i+op)%6];
            if(wiki) emit(column(t.group,6)+column(title,30)+column(to_wstring(reading+i),5)+stamps[n-1-i]);
            else emit(column(L"OPS-"+to_wstring(480+row+i),9)+column(op==4?L"High":L"Medium",8)+column(t.group,10)+column(state,13)+title);
        }
        emit(to_wstring(count)+L" results",kTextMuted);
        return;
    }

    if (d==Dialect::capture) {
        // Read the same ring buffer as the packet list, including frame numbers and lengths.
        std::array<const PacketEntry*,140> matches{};
        int count=0;
        int sum=0;
        for (const auto& packet : packets_) {
            if (!same_command(std::wstring_view(packet.proto).substr(0,name.size()),name)) continue;
            matches[count++]=&packet;
            sum+=packet.length;
        }
        if (op==8) emit(to_wstring(count));
        else if(op==9) emit(to_wstring(sum));
        else if (!count) emit(L"No matching frames in capture buffer",kTextMuted);
        else if (op==10) emit(to_wstring(matches[count-1]->length));
        else if (op==4) {
            header(L"Interval           Frames        Bytes");
            emit(column(L"0.0 <> "+fixed(matches[count-1]->rel_time),17)+column(to_wstring(count),12)+to_wstring(sum));
        } else if (op==5) {
            std::partial_sort(matches.begin(),matches.begin()+std::min(5,count),matches.begin()+count,
                [](auto a,auto b){return a->length>b->length;});
            for(int i=0;i<std::min(5,count);++i)emit(to_wstring(matches[i]->length));
        } else if (op==6 || op==2) {
            const auto& packet=*matches[0];
            if(op==6) {
                emit(L"{ \"_source\": { \"layers\": {");
                emit(L"  \"frame.number\": [\""+to_wstring(packet.number)+L"\"],");
                emit(L"  \"frame.len\": [\""+to_wstring(packet.length)+L"\"]");
                emit(L"} } }");
            } else {
                header(L"Frame "+to_wstring(packet.number)+L": "+to_wstring(packet.length)+L" bytes on wire");
                emit(L"    Arrival Time: "+packet.arrival_time);
                emit(L"    Time since first frame: "+fixed(packet.rel_time)+L" seconds");
                emit(L"Internet Protocol Version "+to_wstring(packet.ip_ver));
                emit(L"    Source: "+packet.src+L":"+to_wstring(packet.src_port));
                emit(L"    Destination: "+packet.dst+L":"+to_wstring(packet.dst_port));
                emit(packet.proto+L"    "+packet.info,kCyan);
            }
        } else {
            const int start=op==3?std::max(0,count-12):0;
            const int stop=op==3||op==7?count:std::min(count,op==11?8:12);
            for(int i=start;i<stop;++i){
                const auto& packet=*matches[i];
                if(op==11)emit(to_wstring(packet.number)+L"    "+packet.info);
                else emit((op==3||op==7?Str{}:column(to_wstring(packet.number),8))+
                    fixed(packet.rel_time)+(op==7?L",":L"    ")+to_wstring(packet.length));
            }
        }
        return;
    }
    if (d==Dialect::sip) {
        const Str protocol=L"SIP";
        const Str frame=to_wstring(101+index);
        const Str bytes=to_wstring(94+index*61);
        const Str methods[]={L"INVITE",L"ACK",L"BYE"};
        if(op==0) {
            for(const auto& method:methods)emit(method+L"    "+hash+L"@pbx.example");
        } else if(op==2) {
            header(L"Frame "+frame+L": "+bytes+L" bytes on wire, interface 0");
            emit(L"    Arrival Time: "+current_date_iso()+L" "+stamps[0]);
            emit(L"    Frame Length: "+bytes+L" bytes");
            emit(L"    Capture Length: "+bytes+L" bytes");
            emit(L"Ethernet II, Src: 02:00:00:00:01:11, Dst: 02:00:00:00:02:22");
            emit(L"Internet Protocol Version 4, Src: 192.0.2.10, Dst: 198.51.100.20");
            emit(L"User Datagram Protocol, Src Port: 5060, Dst Port: 5060");
            emit(L"    Protocol: "+protocol,kCyan);
        } else if(op==4){
            header(L"================ IO Statistics ================");
            emit(L"Interval           Frames        Bytes");
            emit(L"0.000 <> 1.000     "+to_wstring(n)+L"             "+to_wstring(n*(94+index*61)+n*(n-1)/2));
        } else if(op==6) {
            emit(L"{ \"_source\": { \"layers\": {");
            emit(L"  \"frame.number\": [\""+frame+L"\"],");
            emit(L"  \"frame.len\": [\""+bytes+L"\"]");
            emit(L"} } }");
        } else if(op==8)emit(to_wstring(n));
        else if(op==9)emit(to_wstring(n*(94+index*61)+n*(n-1)/2));
        else if(op==10)emit(to_wstring(94+index*61+n-1));
        else {

            const int start=op==3?n-12:0;
            const int stop=op==11?8:op==5?5:op==7||op==3?n:op==0?3:12;
            for(int i=start;i<stop;++i) {
                const Str num=to_wstring(101+index+4*i);
                const Str len=to_wstring(94+index*61+(op==5?n-i-1:i));
                const Str seconds=fixed(i*.04+.01*index);
                if(op==11)emit(num+L"    "+methods[i%3]);
                else if(op==5)emit(len);
                else if(op==7)emit(seconds+L","+len);
                else emit((op==3?Str{}:num+L"    ")+seconds+L"    "+len);
            }
        }
        return;
    }

    if (op==0) {
        switch(scene_) {
        case Kind::tmux_sre:
            header(L"NAME                                  READY   STATUS             RESTARTS   IP            NODE");
            for(const auto& pod:pods_) if(pod.name.starts_with(name))
                emit(column(pod.name,36)+column(pod.ready,6)+column(pod.status,18)+column(to_wstring(pod.restarts),9)+column(Str(env().subnet)+pod.ip_s,13)+pod.node,pod.col);
            break;
        case Kind::proxmox_ceph:
            emit(L"agent: 1");emit(L"boot: order=scsi0;net0");emit(index==1?L"cores: 16":L"cores: 8");
            emit(index==1?L"memory: 65536":index==2?L"memory: 16384":L"memory: 32768");
            emit(index==0?L"name: k8s-ctrl-01":index==1?L"name: pg16-primary":index==2?L"name: envoy-edge-01":L"name: kafka-brk-01");
            emit(L"scsi0: rbd-prod:vm-"+name+L"-disk-0,discard=on,size=80G");emit(L"scsihw: virtio-scsi-single");break;
        case Kind::siem_soc:
            for (const auto& event:ids_events_) {
                if (event.severity.starts_with(name)) emit(event.timestamp+L"    "+t.group+L"    "+value,event.sev_color);
            }
            if (!reading) emit(L"No events in this window",kTextMuted);
            break;
        case Kind::postgres_kafka:
            header(L"application_name | state     | sync_state | replay_lsn");
            emit(column(name,16)+L" streaming   "+column(index?L"async":L"sync",11)+format_lsn(wal_lsn_-reading));
            emit(L"(1 row)",kTextMuted); break;
        case Kind::perf_flamegraph:
            header(L"# Samples: "+value+L" of event 'cycles:u'");
            emit(L"# Overhead    Command       Symbol");
            for(int i=0;i<5;++i)emit(L"    "+fixed(34.0/(i+1))+L"%    worker-"+to_wstring(10+i)+L"     [.] "+name);
            break;
        case Kind::argocd_gitops:
            header(L"apiVersion: argoproj.io/v1alpha1"); emit(L"kind: Application");emit(L"metadata:");
            emit(L"  name: "+name);emit(L"spec:");emit(L"  destination:");emit(L"    namespace: "+t.group);
            emit(L"status:");emit(L"  sync:");emit(L"    revision: "+value);
            emit(argocd_syncing_ || argocd_rev_%2==0?L"    status: OutOfSync":L"    status: Synced",argocd_syncing_ || argocd_rev_%2==0?kAmber:kGreen);break;
        case Kind::ceph_nvme_san:
            emit(L"{");emit(L"  \"id\": "+name+L",");emit(L"  \"hostname\": \""+t.group+L"\",");
            emit(L"  \"osd_objectstore\": \"bluestore\",");emit(L"  \"devices\": \"nvme"+name+L"n1\"");emit(L"}");break;
        case Kind::dns_anycast:
            emit(name+L"."+env().domain+(index==0?L".    60   IN    A    185.44.12.53":L".    300   IN    A    192.0.2."+to_wstring(51+index)),kGreen);
            emit(L";; Query time: "+to_wstring(index+2)+L" msec");emit(L";; SERVER: 127.0.0.1#53(127.0.0.1) (UDP)");
            emit(L";; WHEN: "+current_date_iso()+L" "+now);emit(L";; MSG SIZE  rcvd: 62");break;
        case Kind::terraform_ansible:
            for(int i=0;i<reading;++i)emit(L"module."+name+L"."+t.group+(index==2?L"_deployment":L"_instance")+L".node["+to_wstring(i)+L"]");
            break;
        case Kind::otel_tracing:
            emit(L"{ \"traces\": [");emit(L"  { \"traceID\": \""+hash+hash+hash+hash+L"\",");
            emit(L"    \"rootServiceName\": \""+name+L"\", \"rootTraceName\": \""+t.group+L"\",");
            emit(L"    \"durationMs\": "+value+L" }");emit(L"] }");break;
        case Kind::vault_pki_hsm:
            emit(L"{ \"data\": {");emit(L"  \"issuer_ref\": \""+t.group+L"\",");
            emit(L"  \"allowed_domains\": [\""+name+L"."+env().domain+L"\"],");
            emit(L"  \"ttl\": "+to_wstring(reading*3600)+L", \"allow_subdomains\": true");emit(L"} }");break;
        case Kind::ebpf_xdp_ddos: emit(L"     rx_queue_"+name+L"_packets: "+value);break;
        case Kind::bmc_ipmi_rack:
            header(L"Sensor ID              : "+name);
            emit(L" Sensor Type           : Temperature");emit(L" Sensor Reading        : "+value+L" degrees C");
            emit(L" Status                : ok",kGreen);emit(L" Upper non-critical    : 75.000");emit(L" Upper critical        : 85.000");break;
        case Kind::fiber:
            header(L"terminal    st_astext                                   length_m");
            emit(column(name,10)+L"LINESTRING(331201 5381000,331201 "+to_wstring(5381000+reading)+L")    "+value);break;
        case Kind::ad: case Kind::server: case Kind::hyperv: case Kind::veeam: case Kind::vsphere: case Kind::policy:
            if(scene_==Kind::server){emit(L"Name        : "+t.group);emit(L"DisplayName : "+t.base);emit(L"Status      : Running");emit(L"StartType   : Automatic");}
            else {
                emit(column(key,17)+L": "+name);
                if(scene_==Kind::ad){emit(L"GroupScope         : "+t.group);emit(L"GroupCategory      : Security");emit(L"SamAccountName     : "+name);}
                if(scene_==Kind::hyperv){emit(L"State              : Running");emit(L"Generation         : 2");emit(L"MemoryAssigned     : "+to_wstring(static_cast<long long>(reading)*1048576));}
                if(scene_==Kind::veeam){emit(L"JobType            : Backup");emit(L"IsScheduleEnabled  : True");}
                if(scene_==Kind::vsphere){emit(L"Id                 : HostSystem-host-"+t.id);emit(L"Parent             : "+t.group);}
                if(scene_==Kind::policy){emit(L"Id                 : "+hash+L"-8300-41ad-af93-0012c30fbb22");emit(L"GpoStatus          : AllSettingsEnabled");emit(L"ModificationTime   : "+current_date_iso()+L" "+now);}
            }
            break;
        case Kind::events:
            header(L"TimeCreated               Id    LevelDisplayName");
            for(int i=0;i<8;++i) emit(current_date_iso()+L" "+stamps[n-i-1]+L"       "+column(to_wstring(values[n-1-i]),5)+(i==3?L"Warning":L"Information"),i==3?kAmber:kTextNormal);
            break;
        case Kind::rdp:
            header(L" SESSIONNAME       USERNAME                 ID  STATE   TYPE");
            emit(L" services                                    0  Disc");
            emit(L" console                                     1  Conn");
            emit(L" rdp-tcp#"+to_wstring(index)+L"         ops-"+t.id+L"                  2  Active");
            emit(L" rdp-tcp                                 65536  Listen");break;
        case Kind::sql:
            header(L"id           updated_at");for(int i=0;i<std::min(8,reading);++i)emit(column(to_wstring(10000+reading-i),11)+current_date_iso()+L" "+stamps[n-1-i]);
            emit(L"("+to_wstring(std::min(8,reading))+L" rows affected)",kTextMuted);break;
        case Kind::inventory: case Kind::dbeaver:
            header(L"column_name         data_type             "+Str(scene_==Kind::dbeaver?L"is_nullable":L""));
            emit(L"id                  bigint                "+Str(scene_==Kind::dbeaver?L"NO":L""));
            emit(L"created_at          timestamp             "+Str(scene_==Kind::dbeaver?L"NO":L""));
            emit(L"status              character varying     "+Str(scene_==Kind::dbeaver?L"YES":L""));break;
        case Kind::gitlab:
            emit(L"Running with gitlab-runner 17.8.0 on "+t.group);
            emit(L"Preparing environment",kCyan);emit(L"Checking out "+hash+L" as detached HEAD");
            emit(L"Executing step_script stage of the job");emit(L"$ ./ci/"+t.base+L".sh");
            emit(L"Uploading artifacts ... 201 Created");emit(L"Job succeeded",kGreen);break;
        case Kind::postman:
            header(L"HTTP/1.1 200 OK     "+value+L" ms");emit(L"Content-Type: application/json");emit(L"ETag: \""+hash+L"\"");
            emit(L"");emit(L"{");emit(L"  \"id\": "+t.id+L",");emit(L"  \"updated_at\": \""+current_date_iso()+L"T"+now+L"\",");
            emit(L"  \"metadata\": { \"collection\": \""+t.base+L"\" }");emit(L"}");break;
        case Kind::powerbi:
            header(column(key,19)+column(dim,14)+metric);
            emit(column(name,19)+column(t.group,14)+value,kGreen);
            break;
        case Kind::ups: case Kind::excel: emit(value,kGreen);break;
        case Kind::drawio:
            header(name+L"  ["+t.group+L"]");
            emit(L"  ├─ "+metric+L" = "+value);
            emit(L"  ├─ mxGeometry x=120 y=240 width=160 height=64");
            emit(L"  └─ style=rounded;whiteSpace=wrap;html=1;");
            break;
        default:
            if(api){header(L"HTTP/1.1 200 OK");emit(L"Content-Type: application/json");emit(L"");json();}
            else if(d==Dialect::python && scene_!=Kind::uptime){
                auto sorted=values;std::sort(sorted.begin(),sorted.begin()+n);
                double variance=0;
                for(int i=0;i<n;++i)variance+=std::pow(values[i]-static_cast<double>(total)/n,2);
                header(L"         "+metric);emit(L"count    "+to_wstring(n));emit(L"mean     "+mean);
                emit(L"std      "+fixed(std::sqrt(variance/(n-1))));emit(L"min      "+minval);
                for(int q:{25,50,75})emit(to_wstring(q)+L"%      "+to_wstring(sorted[q*(n-1)/100]));
                emit(L"max      "+maxval);
            } else {
                header(column(key,19)+column(dim,14)+metric);
                if (sql) {
                    std::sort(values.begin(),values.begin()+n);
                    const auto end=std::unique(values.begin(),values.begin()+n);
                    for(auto it=end;it!=values.begin();)emit(column(name,19)+column(t.group,14)+to_wstring(*--it));
                } else {
                    for(int i=0;i<n;++i) emit(column(name,19)+column(t.group,14)+to_wstring(values[n-i-1]));
                }
            }
        }
        return;
    }

    const Str time=d==Dialect::ps || d==Dialect::excel || d==Dialect::dax ? L"Time" : L"observed_at";
    const Str full=column(now,10)+column(name,18)+column(t.group,14)+value;
    if (op==2 || op==6) {
        if (d==Dialect::excel && op==6) emit(now+L" / "+name+L" / "+t.group+L" / "+value);
        else if (d==Dialect::dax && op==6) {header(L"Currency");emit(t.group);}
        else if (d==Dialect::jq && op==6) emit(L"{\""+key+L"\":\""+name+L"\",\""+metric+L"\":"+value+L",\""+dim+L"\":\""+t.group+L"\"}");
        else if (op==6 || api || d==Dialect::jq) json();
        else if (csv) emit(now+L","+name+L","+t.group+L","+value);
        else if (sql || d==Dialect::excel || d==Dialect::dax) {
            header(column(time,10)+column(key,18)+column(dim,14)+metric);emit(full);
        } else {
            const Str sep = d==Dialect::ps ? L": " : L"  ";
            emit(column(time,16)+sep+now);emit(column(key,16)+sep+name);
            emit(column(dim,16)+sep+t.group);emit(column(metric,16)+sep+value,kGreen);
            if (d==Dialect::python)emit(L"dtype: object",kTextMuted);
        }
    } else if (op==4) {
        if(api || d==Dialect::jq)emit(L"{ \"min\": "+minval+L", \"max\": "+maxval+L", \"avg\": "+mean+L" }");
        else if(d==Dialect::ps) {
            emit(L"Count    : "+to_wstring(n));emit(L"Average  : "+mean);emit(L"Maximum  : "+maxval);emit(L"Minimum  : "+minval);emit(L"Property : "+metric);
        } else if(d==Dialect::python) {emit(L"min     "+minval);emit(L"max     "+maxval);emit(L"mean    "+mean);emit(L"Name: "+metric+L", dtype: float64");}
        else {if(!csv)header(L"min         max         avg");emit(column(minval,10)+column(maxval,10)+mean);}
    } else if(op==8 || op==9 || op==10) {
        const Str result=op==8 ? to_wstring(n) : op==9 ? to_wstring(total) : d==Dialect::dax ? maxval : value;
        if(sql || d==Dialect::dax)header(op==8?L"count":op==9?L"sum":metric);
        if(api)emit(L"{ \""+Str(op==9?L"sum":metric)+L"\": "+result+L" }");
        else emit(result,kGreen);
        if(sql)emit(L"(1 row)",kTextMuted);
    } else {
        const bool delta = op==11 && d!=Dialect::dax;
        const bool ext = (d==Dialect::dax || d==Dialect::excel) && op==1;
        const bool show_group=op==1 && !ext;
        const Str field=delta?L"delta":metric;
        std::array<int,24> order{};
        std::iota(order.begin(),order.end(),0);
        if(op==5) std::sort(order.begin(),order.begin()+n,[&](int a,int b){return values[a]>values[b];});
        if(op==1) std::reverse(order.begin(),order.begin()+n);
        const int count=op==1?12:op==5?5:n-(delta?1:0);
        if(api && op!=7) emit(L"[");
        else if(op==7) {
            if(d==Dialect::ps) header(L"\"Time\",\""+metric+L"\"");
            else if(csv || d==Dialect::python || d==Dialect::cad || api) header(time+L","+metric);
        } else if(!raw || (d==Dialect::ps && !delta)) {
            header(column(time,10)+(ext?column(key,18):L"")+(show_group||ext?column(dim,14):L"")+field);
            if(d==Dialect::ps)emit(L"----        "+Str(show_group?L"--------        ":L"")+L"--------",kTextMuted);
        }
        for(int i=0;i<count;++i) {
            const int j=order[i+(delta?1:0)];
            const Str v=to_wstring(values[j]-(delta?values[j-1]:0));
            if(op==7) {
                if(d==Dialect::ps)emit(L"\""+stamps[j]+L"\",\""+v+L"\"");
                else emit((d==Dialect::jq?L"\""+stamps[j]+L"\"":stamps[j])+L","+v);
            } else if(api)emit(L"  { \"observed_at\": \""+stamps[j]+L"\", "+(show_group?L"\""+dim+L"\": \""+t.group+L"\", ":L"")+L"\""+field+L"\": "+v+L" }"+(i+1<count?L",":L""));
            else if(delta && (d==Dialect::ps || d==Dialect::jq))emit(v);
            else emit(column(stamps[j],10)+(ext?column(name,18):L"")+(show_group||ext?column(t.group,14):L"")+v,
                      j==n-1?kGreen:kTextNormal);
        }
        if(api && op!=7)emit(L"]");
        if(sql)emit(L"("+to_wstring(count)+L" rows)",kTextMuted);
    }
    return;
}
} // namespace bosskey::win
