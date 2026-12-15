#include "bosskey/windows/workspaces.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace bosskey::win {

using namespace live_detail;

namespace {

struct SceneCmdBank {
    const wchar_t* const* items;
    std::size_t count;
};

using boss_key::LiveSceneKind;

constexpr std::array<ConsoleProfile, boss_key::kLiveSceneCount> kConsoleProfiles{{
    {L"tmux · ops-sh", L"ops", L"sre", L"~/runbooks", L"Pods", L"kubectl -n prod-core get pods -o wide", kGreen},
    {L"Capture shell · eth0", L"capture", L"tap-01", L"/var/captures", L"Sample", L"tshark -i eth0 -c 5", kSky, true},
    {L"Prometheus queries · :9090", L"sre", L"prom-01", L"~/slo", L"p99", L"promtool query instant http://localhost:9090 'histogram_quantile(0.99, sum by (le) (rate(http_request_duration_seconds_bucket[5m])))'", kOrange, true},
    {L"PVE node shell", L"root", L"pve-01", L"~", L"Quorum", L"pvecm status", kOrange},
    {L"SOC · sensor shell", L"analyst", L"suricata-01", L"/var/log/suricata", L"Events", L"tail -n 6 /var/log/suricata/fast.log", kAmber, true},
    {L"Routing CLI · core-01", L"netops", L"core-01", L"", L"BGP", L"show bgp summary", kCyan},
    {L"DBA shell · ledger_prod", L"dba", L"pg16-primary", L"~/sql", L"Activity", L"psql -d ledger_prod -c 'SELECT pid, usename, state FROM pg_stat_activity;'", kSky},
    {L"Profiler shell · perf", L"sre", L"worker-07", L"/var/tmp/perf", L"Report", L"perf report --stdio --percent-limit 5", kOrange},
    {L"GitOps shell · prod-ledger-core", L"deploy", L"gitops-01", L"~/ledger-config", L"App status", L"argocd app get prod-ledger-core", kCyan, true},
    {L"Ceph admin shell · rbd-prod", L"storage", L"ceph-mon-01", L"/etc/ceph", L"Health", L"ceph status", kAmber},
    {L"DNS diagnostics · anycast", L"dnsops", L"ns-01", L"~/zones", L"Resolve", L"dig +short api.{DOM}", kCyan, true},
    {L"Infrastructure shell · production", L"deploy", L"runner-01", L"~/infra/prod", L"State", L"terraform state list", kSky},
    {L"Trace query shell · Tempo", L"sre", L"tempo-01", L"~/traces", L"Ready", L"curl -s http://tempo:3200/ready", kSky, true},
    {L"Vault operator shell", L"pki", L"vault-01", L"~/pki", L"Seal status", L"vault status", kAmber, true},
    {L"Linux datapath shell · eth0", L"netops", L"edge-01", L"/sys/fs/bpf", L"Programs", L"bpftool prog show", kCyan},
    {L"Management shell · rack R14", L"dcops", L"oob-01", L"~/rack-r14", L"Sensors", L"ipmitool -I lanplus -H {SUB}.99.11 sdr type Temperature", kGreen, true},
}};

// 22 authentic, context-matched commands for EACH of the 16 systems (352 total).
// Placeholders {DOM}, {SUB}, {CLS}, {ASN} are expanded dynamically for the active datacenter.

static constexpr const wchar_t* kCmdTmux[] = {
    L"kubectl -n prod-core get pods -o wide --sort-by=.status.startTime",
    L"kubectl scale deployment/ledger-engine --replicas=4",
    L"kubectl restart pod/auth-grpc-v3-5c9b2-r7t4n",
    L"systemctl list-units --state=failed --no-pager",
    L"journalctl -u envoy-edge -u kubelet --since '10 min ago' -p warning --no-pager",
    L"ss -tunap | awk '{print $1,$2,$5,$6}' | head -n 12",
    L"ip -br -c addr show && ip -s link show eth0",
    L"iostat -xz 1 2 | grep -E 'Device|nvme'",
    L"vmstat -SM 1 2",
    L"lsof -iTCP -sTCP:LISTEN -P -n | head -n 12",
    L"crictl ps --state Running --quiet | wc -l && crictl stats --no-stream | head -n 6",
    L"dmesg -T --level=err,warn | tail -n 8",
    L"ethtool -S eth0 | grep -E 'rx_packets|tx_packets|rx_missed|err'",
    L"sysctl net.core.somaxconn net.ipv4.tcp_max_syn_backlog vm.swappiness",
    L"df -hT -x tmpfs -x overlay",
    L"free -h --si && cat /proc/loadavg",
    L"ps -eo pid,ppid,user,pcpu,pmem,stat,comm --sort=-pcpu | head -n 10",
    L"kill 4182",
    L"stress --cpu 16 --timeout 4s",
    L"ulimit -Sn && cat /proc/sys/fs/file-nr",
    L"systemd-analyze blame | head -n 8",
    L"uptime && who -u",
};

static constexpr const wchar_t* kCmdWireshark[] = {
    L"filter tls",
    L"filter bgp",
    L"filter dns",
    L"filter quic",
    L"filter retrans",
    L"filter pgsql",
    L"filter ospf",
    L"filter clear",
    L"tshark -i eth0 -c 500 -Y 'tcp.analysis.retransmission || tcp.analysis.dup_ack'",
    L"tshark -i eth0 -q -z conv,tcp -a duration:5",
    L"tshark -i eth0 -q -z io,stat,1,'COUNT(tcp.analysis.retransmission)tcp.analysis.retransmission'",
    L"tcpdump -nn -i eth0 'tcp[tcpflags] & (tcp-syn|tcp-rst) != 0 and port 443' -c 20",
    L"tcpdump -nn -i eth0 -s 0 'port 179 or proto ospf' -w /tmp/routing_cap.pcapng",
    L"ethtool -S eth0 | grep -E 'rx_missed|rx_crc|rx_fifo|tx_err'",
    L"ethtool -g eth0 && ethtool -k eth0 | grep -E 'gro|lro|tso|rx-checksumming'",
    L"nstat -az TcpExtTCPRetransFail TcpExtTCPSynRetrans TcpExtListenDrops",
    L"ss -ti dst {SUB}.12.4 | head -n 10",
    L"conntrack -S && conntrack -C",
    L"tc -s qdisc show dev eth0",
    L"capinfos -c -d -y -i /var/captures/eth0_prod.pcapng",
    L"sysctl net.core.rmem_max net.core.netdev_max_backlog net.ipv4.tcp_congestion_control",
    L"ip -s -s link show dev eth0",
};

static constexpr const wchar_t* kCmdGrafana[] = {
    L"promtool query instant http://localhost:9090 'histogram_quantile(0.99, rate(http_request_duration_seconds_bucket[5m]))'",
    L"promtool query instant http://localhost:9090 'sum(rate(http_requests_total{code=~\"5..\"}[5m])) / sum(rate(http_requests_total[5m]))'",
    L"amtool alert query --alertmanager.url=http://{SUB}.6.10:9093",
    L"alert ack",
    L"stress --inject-load-burst",
    L"curl -s http://localhost:9090/api/v1/targets | jq '{active:(.data.activeTargets|length),dropped:(.data.droppedTargets|length)}'",
    L"curl -s http://thanos-querier:10902/api/v1/stores | jq '.data.store[].name'",
    L"promtool tsdb analyze /var/lib/prometheus/tsdb --limit=10",
    L"promtool check rules /etc/prometheus/rules/slo_burn_rate.yml",
    L"amtool silence query --alertmanager.url=http://{SUB}.6.10:9093",
    L"curl -s http://localhost:3000/api/health && curl -s http://localhost:9090/-/healthy",
    L"kubectl -n monitoring top pods --sort-by=memory",
    L"thanos tools bucket verify --objstore.config-file=/etc/thanos/s3.yml",
    L"curl -s http://{SUB}.12.4:9100/metrics | grep -E '^node_load|^node_memory_MemAvailable'",
    L"promtool query range --step=30s http://localhost:9090 'avg(1 - rate(node_cpu_seconds_total{mode=\"idle\"}[2m]))'",
    L"journalctl -u prometheus -u thanos-sidecar -n 8 --no-pager",
    L"df -h /var/lib/prometheus /var/lib/thanos",
    L"ss -ltnp | grep -E '9090|9093|3000|10902'",
    L"curl -s http://localhost:9093/api/v2/status | jq '.cluster'",
    L"promtool tsdb list /var/lib/prometheus/tsdb | tail -n 8",
    L"kubectl -n monitoring get prometheusrules,servicemonitors | head -n 10",
    L"uptime && free -h",
};

static constexpr const wchar_t* kCmdProxmox[] = {
    L"pvesh get /cluster/resources --type vm --output-format json-pretty | head -n 16",
    L"pvecm status && pvecm nodes",
    L"qm list && pct list",
    L"zpool status -v nvme-r10",
    L"zfs list -o name,used,avail,refer,compressratio -t filesystem,volume",
    L"arc_summary -p 1 && cat /proc/spl/kstat/zfs/arcstats | grep -E 'hits|misses|size'",
    L"ceph health detail && ceph osd stat",
    L"ceph osd df tree | head -n 14",
    L"ha-manager status && ha-manager config",
    L"vzdump 102 --storage pbs-prod --mode snapshot --compress zstd",
    L"qm migrate 108 pve-02 --online --with-local-disks",
    L"pveversion -v | head -n 12",
    L"corosync-cfgtool -s",
    L"pvesm status",
    L"zfs snapshot nvme-r10/vm-102-disk-0@pre-maint-20261209",
    L"pve-firewall status && pve-firewall localnet",
    L"journalctl -u pvedaemon -u pveproxy -n 8 --no-pager",
    L"smartctl -H /dev/nvme0n1 && smartctl -A /dev/nvme0n1 | grep -i temp",
    L"qm status 102 --verbose | head -n 12",
    L"lsblk -o NAME,SIZE,TYPE,FSTYPE,MODEL,ROTA",
    L"zpool iostat -v nvme-r10 1 2",
    L"pveperf /var/lib/vz",
};

static constexpr const wchar_t* kCmdSiem[] = {
    L"filter crit",
    L"filter high",
    L"filter drop",
    L"filter ssh",
    L"filter sql",
    L"filter dns",
    L"filter clear",
    L"block 194.26.135.88/32",
    L"block 45.142.212.0/24",
    L"block 103.149.28.14/32",
    L"nft list table inet filter -a | grep -E 'counter|drop|synproxy'",
    L"suricatasc -c 'iface-stat eth0'",
    L"suricatasc -c 'reload-rules' && suricatasc -c 'uptime'",
    L"wazuh-control status && /var/ossec/bin/agent_control -l | grep Active | head -n 8",
    L"jq -c 'select(.alert.severity==1) | {ts:.timestamp,src:.src_ip,sid:.alert.signature_id}' /var/log/suricata/eve.json | tail -n 6",
    L"nft list set inet filter threat_feed_v4 | head -n 12",
    L"fail2ban-client status sshd && fail2ban-client status envoy-4xx",
    L"auditctl -l | head -n 10",
    L"ausearch -m USER_AUTH,ANOM_ABEND -ts recent | tail -n 8",
    L"cscli decisions list --limit 8",
    L"ss -s && conntrack -L -p tcp --state SYN_RECV | wc -l",
    L"journalctl -u suricata -u wazuh-manager -n 8 --no-pager",
};

static constexpr const wchar_t* kCmdBgp[] = {
    L"show bgp ipv4 unicast summary",
    L"show bgp ipv6 unicast summary",
    L"show bgp ipv4 unicast neighbors 185.44.12.1 received-routes | head -n 14",
    L"show bgp ipv4 unicast neighbors 193.201.40.9 advertised-routes",
    L"bgp flap",
    L"birdc show protocols all | grep -E 'BGP|OSPF|BFD|Established'",
    L"birdc show route count && birdc show memory",
    L"show ip ospf neighbor detail",
    L"show ip ospf database router self-originate",
    L"show bfd peers brief",
    L"show rpki cache-connection && show rpki prefix-table | head -n 10",
    L"show ip route 0.0.0.0/0 detail",
    L"show interfaces xe-0/0/0 extensive | grep -E 'rate|CRC|Drop'",
    L"show lacp interfaces ae0",
    L"mtr -n -r -c 5 185.44.12.1",
    L"traceroute -n -A 1.1.1.1",
    L"show evpn vni detail && show evpn mac vni 10240",
    L"show vxlan vtep",
    L"ip -br link show && ip route show summary",
    L"ip neigh show nud reachable | head -n 10",
    L"show bgp community-list {ASN}:100",
    L"show system queues && show chassis hardware",
};

static constexpr const wchar_t* kCmdPostgres[] = {
    L"psql -c \"SELECT pid, usename, state, wait_event, left(query,60) FROM pg_stat_activity WHERE state!='idle';\"",
    L"SELECT entity_id, SUM(net_amount) AS exposure FROM ledger.postings WHERE period='2026-12' GROUP BY 1 LIMIT 20;",
    L"SELECT relname, n_live_tup, n_dead_tup, last_autovacuum FROM pg_stat_user_tables ORDER BY n_dead_tup DESC LIMIT 8;",
    L"SELECT client_addr, sync_state, pg_wal_lsn_diff(pg_current_wal_lsn(), replay_lsn) AS lag_bytes FROM pg_stat_replication;",
    L"pg kill",
    L"patronictl -c /etc/patroni/patroni.yml list",
    L"patronictl -c /etc/patroni/patroni.yml topology",
    L"pg_controldata /var/lib/postgresql/16/main | grep -E 'checkpoint|WAL|state'",
    L"pg_waldump -n 8 000000040000004A00000091",
    L"kafka-consumer-groups.sh --bootstrap-server {SUB}.9.22:9092 --describe --group risk-engine-cg",
    L"kafka-topics.sh --bootstrap-server {SUB}.9.22:9092 --describe --topic settlement.events.v3",
    L"kafka-metadata-quorum.sh --bootstrap-server {SUB}.9.22:9092 describe --status",
    L"SELECT pid, locktype, relation::regclass, mode, granted FROM pg_locks WHERE NOT granted;",
    L"SELECT datname, numbackends, xact_commit, blks_hit, blks_read FROM pg_stat_database WHERE datname='ledger_prod';",
    L"psql -p 6432 -U pgbouncer pgbouncer -c 'SHOW POOLS;'",
    L"psql -p 6432 -U pgbouncer pgbouncer -c 'SHOW STATS;'",
    L"wal-g backup-list --detail | tail -n 6",
    L"wal-g wal-verify integrity timeline",
    L"SELECT pg_size_pretty(pg_database_size('ledger_prod')) AS db_size;",
    L"kafka-log-dirs.sh --bootstrap-server {SUB}.9.22:9092 --describe --topic-list settlement.events.v3",
    L"iostat -xz -d /dev/nvme0n1 1 2",
    L"df -h /var/lib/postgresql /var/lib/kafka",
};

static constexpr const wchar_t* kCmdPerf[] = {
    L"perf record -F 999 -a -g --call-graph dwarf -- sleep 10",
    L"perf top -G --stdio --sort comm,dso,symbol -n 12",
    L"perf stat -a -d -e cycles,instructions,cache-misses,branch-misses -- sleep 2",
    L"strace -f -c -p 4182 --summary-only",
    L"strace -f -T -e trace=epoll_wait,io_uring_enter,futex -p 4182",
    L"bpftrace -e 'profile:hz:99 /pid == 4182/ { @[ustack] = count(); }'",
    L"bpftrace -e 'tracepoint:syscalls:sys_enter_io_uring_enter { @[comm] = count(); }'",
    L"pidstat -w -t -p 4182 1 2",
    L"mpstat -P ALL 1 1 | head -n 14",
    L"numastat -p 4182 && numactl --hardware | head -n 6",
    L"cat /proc/4182/status | grep -E 'Name|Threads|VmRSS|voluntary_ctxt'",
    L"pmap -x 4182 | tail -n 10",
    L"slabtop -o -s c | head -n 12",
    L"sysctl kernel.perf_event_paranoid kernel.kptr_restrict",
    L"objdump -d --disassemble=mlx5e_xmit /usr/lib/debug/vmlinux | head -n 14",
    L"readelf -S /usr/bin/envoy | grep -E 'text|rodata|bss'",
    L"lscpu | grep -E 'Model name|L1d|L2|L3|Flags'",
    L"cat /proc/interrupts | grep -E 'CPU0|mlx5|nvme' | head -n 10",
    L"perf sched latency --sort max | head -n 10",
    L"perf lock contention -ab -- sleep 2",
    L"vmstat -w 1 2",
    L"stress --cpu 16",
};

static constexpr const wchar_t* kCmdArgocd[] = {
    L"argocd app sync prod-ledger-core --prune --strategy hook",
    L"argocd app diff prod-ledger-core --local ./manifests/prod",
    L"argocd app get prod-ledger-core --refresh",
    L"argocd app history prod-ledger-core",
    L"argocd cluster list",
    L"argocd repo list",
    L"kubectl -n argocd get applications.argoproj.io -o wide",
    L"kubectl scale deployment/ledger-engine --replicas=4",
    L"kubectl restart pod/auth-grpc-v3-5c9b2-r7t4n",
    L"kubectl -n prod-core rollout status deploy/ledger-engine",
    L"kubectl -n prod-core get hpa,pdb,networkpolicy",
    L"istioctl proxy-status | head -n 10",
    L"istioctl analyze -n prod-core",
    L"istioctl proxy-config routes deploy/envoy-edge -n ingress | head -n 10",
    L"helm list -A -o table | head -n 10",
    L"kustomize build overlays/{CLS} | grep -E '^kind:|name:' | head -n 12",
    L"kubectl top pods -n prod-core --sort-by=cpu",
    L"kubectl get events -n prod-core --sort-by=.lastTimestamp | tail -n 8",
    L"kubectl auth can-i --list -n prod-core | head -n 10",
    L"argocd app resources prod-ledger-core | head -n 12",
    L"kubectl get virtualservices,gateways,destinationrules -A",
    L"git log -n 6 --oneline --decorate manifests/prod",
};

static constexpr const wchar_t* kCmdCeph[] = {
    L"ceph status",
    L"ceph health detail",
    L"ceph osd tree | head -n 16",
    L"ceph osd df tree | head -n 16",
    L"ceph osd crush dump | jq '.buckets[] | {name,weight}'",
    L"ceph pg stat && ceph pg dump_stuck inactive",
    L"ceph osd deep-scrub osd.11",
    L"rbd ls -l rbd-prod-k8s | head -n 10",
    L"rbd perf image iotop --pool rbd-prod-k8s --iterations 1",
    L"nvme list",
    L"nvme list-subsys",
    L"nvme smart-log /dev/nvme0n1",
    L"nvme error-log /dev/nvme2n1 --log-entries=4",
    L"smartctl -a /dev/nvme1n1 | grep -E 'Temperature|Percentage Used|Media and Data'",
    L"ceph balancer status && ceph balancer eval",
    L"ceph mon stat && ceph quorum_status --format json-pretty | head -n 10",
    L"ceph mgr services",
    L"ceph tell osd.14 perf dump | jq '.osd | {op_r,op_w,op_latency}'",
    L"rdma link show && rdma statistic show",
    L"ibv_devinfo | grep -E 'hca_id|state|active_width|active_speed'",
    L"ceph osd pool stats rbd-prod-k8s",
    L"fio --name=verify_4k --ioengine=io_uring --rw=randread --bs=4k --iodepth=64 --runtime=3",
};

static constexpr const wchar_t* kCmdDns[] = {
    L"dig +dnssec +multi +trace api.{DOM}",
    L"dig @185.44.12.53 +short CHAOS TXT hostname.bind",
    L"kdig @185.44.12.53 +tls +stats AAAA api.{DOM}",
    L"pdns_control show '*' | grep -E 'qps|cache-hit|corrupt|packetcache'",
    L"pdns_control reload && flush dns",
    L"pdnsutil check-zone {DOM}",
    L"pdnsutil show-zone {DOM}",
    L"pdnsutil list-keys {DOM}",
    L"exabgpcli show neighbor summary",
    L"birdc show route export anycast_v4",
    L"dnstap-read -y /var/run/pdns/dnstap.sock | head -n 10",
    L"unbound-control stats_noreset | grep -E 'total.num|cachehits'",
    L"dig +cd +dnssec DNSKEY {DOM}",
    L"dig +short DS {DOM} && dig +short CAA {DOM}",
    L"drill -TD -k /etc/dnssec/root.key api.{DOM}",
    L"ss -lunp | grep :53",
    L"nft list chain inet filter dns_rrl -a",
    L"curl -s -H 'X-API-Key: ***' http://localhost:8081/api/v1/servers/localhost/statistics | head -n 8",
    L"journalctl -u pdns -u exabgp -n 8 --no-pager",
    L"mtr -n -r -c 4 185.44.12.53",
    L"ethtool -S eth0 | grep -i udp",
    L"dig +short HTTPS api.{DOM}",
};

static constexpr const wchar_t* kCmdTerraform[] = {
    L"terraform plan -var-file=prod.tfvars -out=tfplan.bin -parallelism=16",
    L"terraform apply tfplan.bin -parallelism=16",
    L"terraform state list | grep -E 'module.eks|module.rds|module.waf'",
    L"terraform state show module.eks_prod.aws_eks_node_group.compute_v4",
    L"terraform output -json | jq 'keys'",
    L"terraform providers lock -platform=linux_amd64",
    L"terraform validate && tflint --recursive",
    L"terraform refresh -lock-timeout=30s",
    L"ansible-playbook -i inventory/prod.ini playbooks/rolling_upgrade.yml --check --diff",
    L"ansible-playbook -i inventory/prod.ini playbooks/rolling_upgrade.yml --forks=8",
    L"ansible all -i inventory/prod.ini -m ping -f 16",
    L"ansible all -i inventory/prod.ini -m shell -a 'uname -r && uptime -p' -f 16",
    L"ansible-inventory -i inventory/prod.ini --graph",
    L"ansible-vault view group_vars/{CLS}/secrets.yml | head -n 8",
    L"aws sts get-caller-identity && aws eks describe-cluster --name {CLS}",
    L"aws dynamodb describe-table --table-name tfstate-lock-{CLS}",
    L"git status -sb && git diff --stat HEAD~1",
    L"infracost breakdown --path ./environments/{CLS}",
    L"checkov -d ./modules --quiet --compact",
    L"packer validate templates/ubuntu-2404-hardened.pkr.hcl",
    L"awx job_templates list --name rolling_prod",
    L"terraform workspace list && terraform workspace show",
};

static constexpr const wchar_t* kCmdOtel[] = {
    L"curl -s 'http://tempo:3200/api/search?minDuration=40ms&limit=5' | jq '.traces[] | {traceID,rootServiceName,durationMs}'",
    L"curl -s http://tempo:3200/ready && curl -s http://otel-collector:13133/health",
    L"otelcol-contrib validate --config=/etc/otel/collector-prod.yaml",
    L"cilium status --brief",
    L"cilium hubble observe --verdict DROPPED --last 12",
    L"cilium hubble observe --protocol grpc --namespace prod-core --last 10",
    L"cilium bpf lb list | head -n 12",
    L"cilium service list | head -n 10",
    L"kubectl -n observability get pods -o wide",
    L"kubectl -n observability logs ds/ebpf-otel-agent --tail=12",
    L"curl -s http://localhost:8888/metrics | grep -E 'otelcol_receiver_accepted_spans|otelcol_exporter_sent_spans'",
    L"bpftool prog list | grep -iE 'cilium|otel|uprobe'",
    L"grpcurl -plaintext ledger-grpc.{DOM}:443 grpc.health.v1.Health/Check",
    L"curl -s http://tempo:3200/api/traces/4bf92f3577b34da6 | jq '.batches|length'",
    L"kubectl -n prod-core logs deploy/ledger-engine --tail=10",
    L"ss -tnp | grep -E '4317|4318|3200'",
    L"tc filter show dev eth0 ingress",
    L"cilium connectivity test --test pod-to-service --single-node",
    L"promtool query instant http://localhost:9090 'sum by (service) (rate(traces_spanmetrics_calls_total[5m]))'",
    L"stress --trace-latency-spike",
    L"df -h /var/lib/tempo/blocks",
    L"uptime && free -h",
};

static constexpr const wchar_t* kCmdVault[] = {
    L"vault status",
    L"vault operator raft list-peers",
    L"vault operator members",
    L"vault rotate transit/keys/ledger-aes256-gcm96",
    L"vault issue api-gw.{DOM}",
    L"vault issue settlement-worker.{DOM}",
    L"vault issue envoy-ingress.{DOM}",
    L"vault revoke",
    L"vault list pki_int/certs | head -n 12",
    L"vault read -field=certificate pki_int/cert/ca | openssl x509 -noout -subject -dates",
    L"vault audit list -detailed",
    L"vault auth list && vault secrets list",
    L"vault read sys/leases/count type=service",
    L"vault policy list && vault policy read prod-ledger-ro",
    L"openssl x509 -in /etc/pki/mtls.crt -noout -dates -fingerprint -sha256",
    L"openssl ocsp -issuer /etc/pki/ca.pem -cert /etc/pki/mtls.crt -url http://ocsp.{DOM}",
    L"pkcs11-tool --module /usr/lib/libCryptoki2_64.so --list-slots",
    L"pkcs11-tool --module /usr/lib/libCryptoki2_64.so --list-objects --type privkey",
    L"spiffe-helper -config /etc/spiffe/helper.conf -daemon-mode=false",
    L"tail -n 8 /var/log/vault/audit.log | jq -c '{ts:.time,op:.request.operation,path:.request.path}'",
    L"ss -ltnp | grep -E '8200|8201'",
    L"journalctl -u vault -n 8 --no-pager",
};

static constexpr const wchar_t* kCmdXdp[] = {
    L"bpftool prog show",
    L"bpftool prog dump xlated id 412 | head -n 14",
    L"bpftool prog dump jited id 412 | head -n 14",
    L"bpftool map show",
    L"bpftool map dump name xdp_verdict_cnt",
    L"bpftool map dump name xdp_block_v4_lpm | head -n 10",
    L"bpftool net show dev eth0",
    L"xdp-loader status eth0",
    L"xdp attack",
    L"xdp reset",
    L"ethtool -x eth0 && ethtool -l eth0",
    L"ethtool -S eth0 | grep -E 'xdp_drop|xdp_redirect|rx_queue_0|rx_missed'",
    L"ethtool -c eth0",
    L"cat /proc/softirqs | grep -E 'CPU0|NET_RX|NET_TX'",
    L"tc -s qdisc show dev eth0 && tc filter show dev eth0 ingress",
    L"nstat -az IpExtInOctets IpExtInNoECTPkts TcpExtTCPAbortOnTimeout",
    L"sysctl net.core.bpf_jit_enable net.core.bpf_jit_harden net.core.netdev_max_backlog",
    L"block 91.240.118.0/24",
    L"block 185.220.101.0/24",
    L"ip -s -s link show dev eth0",
    L"dmesg -T | grep -iE 'mlx5|xdp|bpf' | tail -n 8",
    L"bpftool btf list | head -n 8",
};

static constexpr const wchar_t* kCmdBmc[] = {
    L"ipmitool -I lanplus -H {SUB}.99.11 sdr type Temperature",
    L"ipmitool -I lanplus -H {SUB}.99.11 sdr type Fan",
    L"ipmitool -I lanplus -H {SUB}.99.11 sdr type Voltage",
    L"ipmitool -I lanplus -H {SUB}.99.11 sel elist last 12",
    L"ipmitool -I lanplus -H {SUB}.99.11 chassis status",
    L"ipmitool -I lanplus -H {SUB}.99.11 mc info",
    L"ipmitool -I lanplus -H {SUB}.99.11 fru print 0",
    L"ipmi fan boost",
    L"ipmi rescan sdr",
    L"edac-util -v && edac-util --status",
    L"racadm -r {SUB}.99.11 get System.Power.Realtime",
    L"racadm -r {SUB}.99.11 get System.ThermalSettings",
    L"racadm -r {SUB}.99.11 getsensorinfo | head -n 12",
    L"snmpwalk -v3 -l authPriv pdu-a1.{DOM} .1.3.6.1.4.1.318.1.1.12.2.3",
    L"dmidecode -t memory | grep -E 'Size:|Speed:|Locator:' | head -n 12",
    L"dmidecode -t bios | head -n 10",
    L"lspci -nn | grep -iE 'Mellanox|NVMe|Ethernet|Crypto'",
    L"sensors -u | head -n 14",
    L"mcelog --client && ras-mc-ctl --summary",
    L"smartctl --scan-open",
    L"dmesg -T | grep -iE 'edac|acpi|pcie|thermal|ipmi' | tail -n 8",
    L"ipmitool -I lanplus -H {SUB}.99.21 power status",
};

[[nodiscard]] SceneCmdBank bank_for_scene(boss_key::LiveSceneKind scene) noexcept {
    if (const auto* ws = workspaces::lookup(scene)) return {ws->commands.data(), ws->commands.size()};
    switch (scene) {
    case boss_key::LiveSceneKind::tmux_sre:          return {kCmdTmux,      std::size(kCmdTmux)};
    case boss_key::LiveSceneKind::wireshark_dpi:     return {kCmdWireshark, std::size(kCmdWireshark)};
    case boss_key::LiveSceneKind::noc_grafana:       return {kCmdGrafana,   std::size(kCmdGrafana)};
    case boss_key::LiveSceneKind::proxmox_ceph:      return {kCmdProxmox,   std::size(kCmdProxmox)};
    case boss_key::LiveSceneKind::siem_soc:          return {kCmdSiem,      std::size(kCmdSiem)};
    case boss_key::LiveSceneKind::bgp_topology:      return {kCmdBgp,       std::size(kCmdBgp)};
    case boss_key::LiveSceneKind::postgres_kafka:    return {kCmdPostgres,  std::size(kCmdPostgres)};
    case boss_key::LiveSceneKind::perf_flamegraph:   return {kCmdPerf,      std::size(kCmdPerf)};
    case boss_key::LiveSceneKind::argocd_gitops:     return {kCmdArgocd,    std::size(kCmdArgocd)};
    case boss_key::LiveSceneKind::ceph_nvme_san:     return {kCmdCeph,      std::size(kCmdCeph)};
    case boss_key::LiveSceneKind::dns_anycast:       return {kCmdDns,       std::size(kCmdDns)};
    case boss_key::LiveSceneKind::terraform_ansible: return {kCmdTerraform, std::size(kCmdTerraform)};
    case boss_key::LiveSceneKind::otel_tracing:      return {kCmdOtel,      std::size(kCmdOtel)};
    case boss_key::LiveSceneKind::vault_pki_hsm:     return {kCmdVault,     std::size(kCmdVault)};
    case boss_key::LiveSceneKind::ebpf_xdp_ddos:     return {kCmdXdp,       std::size(kCmdXdp)};
    case boss_key::LiveSceneKind::bmc_ipmi_rack:     return {kCmdBmc,       std::size(kCmdBmc)};
    default:                                         return {kCmdTmux,      std::size(kCmdTmux)};
    }
}

void replace_all(std::wstring& s, std::wstring_view from, std::wstring_view to) {
    for (std::size_t pos = s.find(from); pos != std::wstring::npos; pos = s.find(from, pos + to.size())) {
        s.replace(pos, from.size(), to);
    }
}

} // namespace

const ConsoleProfile& LiveSceneSession::console_profile() const noexcept {
    if (const auto* ws = workspaces::lookup(scene_)) return ws->profile;
    const int index = std::clamp(static_cast<int>(scene_) - 1, 0, boss_key::kLiveSceneCount - 1);
    return kConsoleProfiles[static_cast<std::size_t>(index)];
}

std::wstring LiveSceneSession::console_prompt() const {
    const auto& profile = console_profile();
    if (workspaces::lookup(scene_)) {
        if (scene_>=LiveSceneKind::ad && scene_<=LiveSceneKind::rdp) return L"PS C:\\Ops> ";
        switch(scene_) {
        case LiveSceneKind::winbox: return L"[ops@"+std::wstring(env().cluster)+L"] > ";
        case LiveSceneKind::sql: return L"sql> ";
        case LiveSceneKind::dbeaver: case LiveSceneKind::inventory: case LiveSceneKind::imports:
        case LiveSceneKind::vlans: case LiveSceneKind::leases: case LiveSceneKind::etl: case LiveSceneKind::bms: case LiveSceneKind::floor:
        case LiveSceneKind::fiber: case LiveSceneKind::gantt: case LiveSceneKind::matrix:
            return std::wstring(profile.host_role) + L"=> ";
        case LiveSceneKind::notebook: case LiveSceneKind::iops: case LiveSceneKind::uptime:
        case LiveSceneKind::jobs: case LiveSceneKind::latency: case LiveSceneKind::spectrum:
            return L">>> ";
        case LiveSceneKind::excel: return L"fx  ";
        case LiveSceneKind::powerbi: return L"DAX > ";
        case LiveSceneKind::jira: return L"JQL > ";
        case LiveSceneKind::wiki: return L"CQL > ";
        case LiveSceneKind::packet: return L"SW-CORE# ";
        case LiveSceneKind::vscode: case LiveSceneKind::idea: case LiveSceneKind::merge:
            return L"~/src/"+std::wstring(env().cluster)+L" (main) $ ";
        default: return std::wstring(profile.host_role) + L" / " + env().cluster + L" > ";
        }
    }
    const std::wstring host = std::wstring(env().cluster) + L"-" + profile.host_role;
    if (scene_ == LiveSceneKind::bgp_topology) return host + L"# ";
    return std::wstring(profile.user) + L"@" + host + L":" + profile.directory
        + (std::wstring_view(profile.user) == L"root" ? L"# " : L"$ ");
}

std::wstring LiveSceneSession::expand_console_context(std::wstring command) const {
    const auto& e = env();
    replace_all(command, L"{DOM}", e.domain);
    replace_all(command, L"{SUB}", e.subnet);
    replace_all(command, L"{CLS}", e.cluster);
    replace_all(command, L"{ASN}", e.asn);
    return command;
}

void LiveSceneSession::complete_console_input() {
    if (cmd_input_.empty()) {
        cmd_input_ = quick_console_command();
    } else {
        ensure_reports();
        for (const auto& candidate : reports_) {
            if (candidate.size() > cmd_input_.size() && candidate.starts_with(cmd_input_)) {
                cmd_input_ = candidate;
                cmd_cursor_from_end_ = 0;
                cmd_template_.clear();
                cmd_template_pos_ = 0;
                return;
            }
        }
        const auto bank = bank_for_scene(scene_);
        for (std::size_t i = 0; i < bank.count; ++i) {
            auto candidate = expand_console_context(bank.items[i]);
            if (candidate.size() > cmd_input_.size() && candidate.starts_with(cmd_input_)) {
                cmd_input_ = std::move(candidate);
                cmd_cursor_from_end_ = 0;
                break;
            }
        }
    }
    cmd_template_.clear();
    cmd_template_pos_ = 0;
}

bool LiveSceneSession::try_emit_rich_context_output(const std::wstring& low) {
    const auto& e = env();
    auto has = [&](std::wstring_view s) { return low.find(s) != std::wstring::npos; };
    const auto starts = [&](std::wstring_view s) { return low.starts_with(s); };
    auto emit = [&](const std::wstring& s, std::uint32_t col = kTextNormal) {
        push_console_line(s, col);
        cli_history_.push_back(s);
    };

    if (low == L"kubectl -n prod-core get pods -o wide") {
        emit(L"NAME                              READY   STATUS              RESTARTS   IP                 NODE");
        for (const auto& pod : pods_) {
            if (pod.ns != L"prod-core") continue;
            const auto ip = std::wstring(e.subnet) + pod.ip_s;
            wchar_t line[176]{};
            std::swprintf(line, std::size(line), L"%-33ls %-7ls %-19ls %-10d %-18ls %ls",
                          pod.name.c_str(), pod.ready.c_str(), pod.status.c_str(), pod.restarts,
                          ip.c_str(), pod.node.c_str());
            emit(line);
        }
        return true;
    }
    if (low == L"tshark -i eth0 -c 5") {
        emit(L"Capturing on 'eth0'", kTextMuted);
        const auto count = std::min<std::size_t>(5, packets_.size());
        for (auto it = packets_.end() - count; it != packets_.end(); ++it) {
            wchar_t line[384]{};
            std::swprintf(line, std::size(line), L"%5u %12.6f %ls \u2192 %ls  %ls %u  %ls",
                          it->number, it->rel_time, it->src.c_str(), it->dst.c_str(),
                          it->proto.c_str(), static_cast<unsigned>(it->length), it->info.c_str());
            emit(line);
        }
        emit(std::to_wstring(count) + L" packets captured", kTextMuted);
        return true;
    }
    if (starts(L"promtool query instant ") && has(L"http_request_duration_seconds_bucket")
        && !series_lat_p99_.empty()) {
        wchar_t result[120]{};
        std::swprintf(result, std::size(result), L"{} => %.6f", series_lat_p99_.back() / 1000.0);
        emit(result);
        return true;
    }
    if (starts(L"promtool query instant ") && has(L"http_requests_total") && !series_err_.empty()) {
        wchar_t result[120]{};
        std::swprintf(result, std::size(result), L"{} => %.6f", series_err_.back() / 100.0);
        emit(result);
        return true;
    }
    if (low == L"pvecm status" || starts(L"pvecm status && ")) {
        emit(L"Cluster information", kTextBright);
        emit(L"-------------------");
        emit(L"Name:             " + std::wstring(e.cluster));
        emit(L"Transport:        knet");
        emit(L"");
        emit(L"Quorum information", kTextBright);
        emit(L"------------------");
        emit(L"Quorum provider:  corosync_votequorum");
        emit(L"Nodes:            4");
        emit(L"Quorate:          Yes");
        return true;
    }
    if (low == L"tail -n 6 /var/log/suricata/fast.log") {
        const auto count = std::min<std::size_t>(6, ids_events_.size());
        for (auto it = ids_events_.rbegin() + (ids_events_.size() - count); it != ids_events_.rend(); ++it) {
            emit(L"[" + it->timestamp + L"] " + it->rule_id + L" " + it->signature
                 + L" [" + it->severity + L"] " + it->src_ip + L" -> " + e.subnet + L".12.4:" + it->dst_port,
                 it->sev_color);
        }
        return true;
    }
    if (low == L"show bgp summary" || starts(L"show bgp ipv4 unicast summary")) {
        emit(L"IPv4 Unicast Summary", kTextBright);
        emit(L"Neighbor        V     AS   Up/Down    State/PfxRcd");
        emit(std::wstring(L"185.44.12.1     4    174   ") + (bgp_flapping_ ? L"00:00:02   Active" : L"142d08h    938412"),
             bgp_flapping_ ? kAmber : kTextNormal);
        emit(L"193.201.40.9    4   3356   89d14h     937885");
        return true;
    }
    if (starts(L"psql ") && has(L"pg_stat_activity")) {
        const bool show_query = has(L"wait_event, left(query,60)");
        emit(show_query ? L"  pid  | usename  |        state        | wait_event       | left"
                        : L"  pid  | usename  |        state");
        emit(show_query ? L"-------+----------+---------------------+------------------+------"
                        : L"-------+----------+---------------------");
        std::size_t rows = 0;
        for (const auto& q : sql_queries_) {
            if (has(L"state!='idle'") && q.state == L"idle") continue;
            wchar_t line[192]{};
            if (show_query) {
                std::swprintf(line, std::size(line), L" %5d | %-8ls | %-19ls | %-16ls | %.60ls",
                              q.pid, q.user.c_str(), q.state.c_str(), q.wait.c_str(), q.query.c_str());
            } else {
                std::swprintf(line, std::size(line), L" %5d | %-8ls | %ls",
                              q.pid, q.user.c_str(), q.state.c_str());
            }
            emit(line);
            ++rows;
        }
        emit(L"(" + std::to_wstring(rows) + (rows == 1 ? L" row)" : L" rows)"), kTextMuted);
        return true;
    }
    if (low == L"perf report --stdio --percent-limit 5") {
        emit(L"# Samples: 21K of event 'cycles'");
        emit(L"# Overhead  Command       Shared Object       Symbol");
        emit(L"# ........  ............  ..................  .............................");
        emit(L"    14.21%  envoy         libcrypto.so.3      [.] aesni_gcm_encrypt_avx512");
        emit(L"    10.14%  ksoftirqd/7   [kernel.kallsyms]  [k] mlx5e_xmit");
        emit(L"     8.12%  envoy         [kernel.kallsyms]  [k] __x64_sys_io_uring_enter");
        return true;
    }
    if (starts(L"argocd app get ")) {
        emit(L"Name:               argocd/prod-ledger-core");
        emit(L"Project:            production");
        emit(L"Namespace:          prod-core");
        emit(L"Target:             main");
        const bool synced = argocd_rev_ % 2 == 1;
        emit(std::wstring(L"Sync Status:        ") + (synced ? L"Synced" : L"OutOfSync"), synced ? kTextNormal : kAmber);
        emit(std::wstring(L"Health Status:      ") + (argocd_syncing_ ? L"Progressing" : L"Healthy"));
        return true;
    }
    if (starts(L"argocd app history ")) {
        emit(L"ID     DEPLOYED AT         REVISION");
        emit(L"24     " + current_date_iso() + L"T08:41:12  " + std::to_wstring(argocd_rev_) + L"a9f");
        return true;
    }
    if ((starts(L"argocd app sync ") || starts(L"argocd sync ")) && has(L"--dry-run")) {
        emit(L"Name:               argocd/prod-ledger-core");
        emit(L"Operation:          Sync (dry run)");
        emit(L"Phase:              Succeeded");
        return true;
    }
    if (starts(L"argocd app diff ")) {
        if (argocd_rev_ % 2 == 0) {
            emit(L"===== apps/Deployment prod-core/ledger-engine =====");
            emit(L"-  image: registry/ledger-engine:2.17.8", kRed);
            emit(L"+  image: registry/ledger-engine:2.17.9", kGreen);
        }
        return true;
    }
    if (low == L"ceph status" || low == L"ceph -s" || starts(L"ceph status && ")) {
        emit(L"  cluster:");
        emit(L"    health: HEALTH_OK");
        emit(L"  services:");
        emit(L"    mon: 3 daemons, quorum ceph-mon-01,ceph-mon-02,ceph-mon-03");
        emit(L"    osd: " + std::to_wstring(osd_temps_.size()) + L" osds: 24 up, 24 in");
        emit(L"  data:");
        emit(L"    pgs: 512 active+clean");
        return true;
    }
    if (starts(L"terraform state list")) {
        emit(L"module.eks_prod.aws_eks_cluster.this");
        emit(L"module.eks_prod.aws_eks_node_group.compute_v4");
        emit(L"module.rds_prod.aws_db_instance.ledger");
        emit(L"module.waf_v2.aws_wafv2_ip_set.threat_feed_v4");
        return true;
    }
    if (starts(L"terraform plan")) {
        emit(L"Plan: 3 to add, 4 to change, 0 to destroy.");
        return true;
    }
    if (low == L"curl -s http://tempo:3200/ready") {
        emit(L"ready");
        return true;
    }
    if (low == L"dig +short api." + std::wstring(e.domain)) {
        emit(L"185.44.12.53");
        return true;
    }
    if (starts(L"dig ") || low == L"dig") {
        emit(L";; SERVER: 185.44.12.53#53(185.44.12.53)");
        emit(L";; Query time: 1 msec");
        return true;
    }
    if (low == L"vault status") {
        emit(L"Key              Value");
        emit(L"---              -----");
        emit(L"Seal Type        shamir");
        emit(L"Initialized      true");
        emit(L"Sealed           false");
        emit(L"Storage Type     raft");
        emit(L"HA Enabled       true");
        emit(L"HA Mode          active");
        return true;
    }
    if (starts(L"ipmitool ") && has(L"sdr type temperature")) {
        constexpr std::array<const wchar_t*, 3> sensors{L"Inlet Temp", L"CPU1 Temp", L"CPU2 Temp"};
        const float base = rack_temps_.front();
        const std::array<float, 3> temperatures{base - 18.0f, base + 7.0f, base + 9.0f};
        for (std::size_t i = 0; i < 3; ++i) {
            wchar_t line[144]{};
            std::swprintf(line, std::size(line), L"%-17ls | %2zu h | ok  |  7.1 | %.0f degrees C",
                          sensors[i], i + 1, temperatures[i]);
            emit(line);
        }
        return true;
    }
    if (starts(L"ipmitool ") || starts(L"edac-util") || starts(L"racadm ")) {
        emit(L"Chassis Power     : on");
        emit(L"Cooling/Fan Fault : false");
        return true;
    }

    if (has(L"kubectl") || has(L"helm") || has(L"kustomize") || has(L"istioctl") || has(L"crictl")) {
        emit(L"NAMESPACE     NAME                           READY  STATUS     RESTARTS  CPU/MEM     NODE", kSky);
        for (std::size_t i = 0; i < std::min<std::size_t>(5, pods_.size()); ++i) {
            const auto& p = pods_[i];
            wchar_t b[180]{};
            std::swprintf(b, std::size(b), L"%-13ls %-30ls %-6ls %-10ls %-9d %-11ls %ls",
                          p.ns.c_str(), p.name.c_str(), p.ready.c_str(), p.status.c_str(),
                          p.restarts, p.res.c_str(), p.node.c_str());
            emit(b, p.col);
        }
        return true;
    }
    if (has(L"tshark") || has(L"tcpdump") || has(L"capinfos") || has(L"conntrack") || has(L"nstat")) {
        emit(L"Capturing on 'eth0' (mlx5_core 25GbE, link-type EN10MB, snaplen 262144)", kSky);
        emit(L"  " + std::wstring(e.subnet) + L".12.18:51842 <-> " + e.subnet + L".12.4:443  frames=18,412  bytes=24.8MB  retrans=0.02%", kGreen);
        emit(L"  185.44.12.1:179 <-> 185.44.12.2:42918  BGP UPDATE/KEEPALIVE  frames=412  iRTT=0.38ms", kCyan);
        emit(L"  conntrack: entries=48,912 / 524,288 · TcpExtListenDrops=0 · rx_missed=0", kTextMuted);
        return true;
    }
    if (has(L"promtool") || has(L"amtool") || has(L"thanos") || has(L"curl") || has(L"grpcurl")) {
        emit(L"HTTP/2 200 OK  content-type: application/json  x-cluster: " + std::wstring(e.cluster), kGreen);
        emit(L"  p99_latency=18.42ms  http_5xx=0.041%  active_targets=148/148  tsdb_head_series=482,910", kCyan);
        emit(L"  alertmanager: cluster=ready peers=3 active_alerts=" + std::to_wstring(alerts_.size()) + L" silences=1", kTextNormal);
        return true;
    }
    if (has(L"pvesh") || has(L"pvecm") || has(L"qm ") || has(L"pct ") || has(L"vzdump") || has(L"pve") || has(L"corosync") || has(L"ha-manager") || has(L"zfs") || has(L"arc_summary")) {
        emit(L"Cluster " + std::wstring(e.cluster) + L" · Quorum: 4/4 (Quorate) · Corosync ring0_addr=" + e.subnet + L".12.11", kGreen);
        emit(L"  VMID 101 k8s-ctrl-01 (running, 32G) · VMID 102 pg16-primary (running, 64G) · VMID 108 kafka-brk (running)", kTextNormal);
        emit(L"  ZFS nvme-r10: ONLINE · ARC hit=96.4% (48.2 GiB) · compressratio=1.64x · scrub=" + std::to_wstring(static_cast<int>(zfs_scrub_pct_)) + L"%", kCyan);
        return true;
    }
    if (has(L"suricata") || has(L"wazuh") || has(L"agent_control") || has(L"fail2ban") || has(L"audit") || has(L"ausearch") || has(L"cscli") || has(L"nft") || has(L"jq ")) {
        emit(L"Suricata 7.0.8 [eth0]: pkts=48,912,440 drop=0.00% rules=48,291 · Wazuh agents=36/36 Active", kGreen);
        emit(L"  nftables inet filter (gen 94812): " + std::to_wstring(nft_rules_.size()) + L" active rules · threat_feed_v4=18,412 CIDRs", kCyan);
        emit(L"  last_crit: SID 2049812 ET EXPLOIT HTTP/2 Rapid Reset src=194.26.135.88 -> DROP", kAmber);
        return true;
    }
    if (has(L"show ") || has(L"bgp") || has(L"bird") || has(L"ospf") || has(L"mtr") || has(L"traceroute") || has(L"rpki") || has(L"vxlan") || has(L"evpn")) {
        emit(L"Router " + std::wstring(e.fqdn) + L" (" + e.asn + L") · RIB: 938,412 IPv4 / 214,890 IPv6 · RPKI ROV=Valid", kSky);
        emit(L"  185.44.12.1   AS174    " + std::wstring(bgp_flapping_ ? L"Active (BFD DOWN)" : L"Established 142d08h  938,412 pfx"), bgp_flapping_ ? kRed : kGreen);
        emit(L"  193.201.40.9  AS3356   Established  89d14h  937,885 pfx  BFD=Up (0.6ms)", kGreen);
        emit(L"  ae0 (LACP 50GbE): IN 4.82 Gbps (512k pps) · OUT 3.29 Gbps (384k pps) · 0 CRC errors", kCyan);
        return true;
    }
    if (has(L"kafka") || has(L"patroni") || has(L"pg_") || has(L"pgbouncer") || has(L"wal-g")) {
        emit(L"Patroni HA (" + std::wstring(e.cluster) + L"): pg16-node-01 Leader TL=4 LSN=4A/91F84C00 · pg16-node-02 Sync Lag=0.8ms", kGreen);
        emit(L"  pgbouncer pools: cl_active=184 sv_active=42 maxwait=0.002s · wal-g basebackup verified OK", kCyan);
        emit(L"  Kafka KRaft (6 brokers, ISR 3/3): topic=settlement.events.v3 total_lag=412 msgs", kTextNormal);
        return true;
    }
    if (has(L"perf") || has(L"strace") || has(L"bpftrace") || has(L"pidstat") || has(L"mpstat") || has(L"numastat") || has(L"pmap") || has(L"slabtop") || has(L"objdump") || has(L"readelf") || has(L"lscpu") || has(L"interrupts")) {
        emit(L" 14.21%  libcrypto.so.3   [.] aesni_gcm_encrypt_avx512      (IPC=2.41, L3 miss=1.82%)", kOrange);
        emit(L" 10.14%  [kernel.vmlinux] [k] mlx5e_xmit                    (42.1k ctx_sw/s)", kRed);
        emit(L"  8.12%  [kernel.vmlinux] [k] __x64_sys_io_uring_enter      (NUMA node0 local=99.4%)", kSky);
        return true;
    }
    if (has(L"ceph") || has(L"nvme") || has(L"smartctl") || has(L"rbd") || has(L"rdma") || has(L"ibv_") || has(L"fio") || has(L"lsblk")) {
        const int osd = selected_node_ % 24;
        wchar_t osd_line[160]{};
        std::swprintf(osd_line, std::size(osd_line),
                      L"  osd.%d (/dev/nvme%dn1): %.1fC · %.1fk IOPS · media_errors=0 · up+in",
                      osd, osd % 6, osd_temps_[static_cast<std::size_t>(osd)], osd_iops_[static_cast<std::size_t>(osd)]);
        emit(L"RDMA RoCEv2 (mlx5_0): PORT_ACTIVE 25GbE · 24 NVMe OSDs up+in · 512 PGs active+clean", kGreen);
        emit(osd_line, kCyan);
        return true;
    }
    if (has(L"pdns") || has(L"kdig") || has(L"drill") || has(L"dnstap") || has(L"unbound") || has(L"exabgp")) {
        emit(L"Anycast VIP 185.44.12.53/32 (" + std::wstring(e.asn) + L") · 8/8 PoPs advertising · QPS=412.8k/s", kSky);
        emit(L"  zone " + std::wstring(e.domain) + L" (Serial 2026120904): DNSSEC ECDSAP256SHA256 valid · CacheHit=98.6%", kGreen);
        return true;
    }
    if (has(L"argocd") || has(L"terraform") || has(L"ansible") || has(L"aws ") || has(L"infracost") || has(L"checkov") || has(L"packer") || has(L"awx") || has(L"git ")) {
        emit(L"Workspace " + std::wstring(e.cluster) + L" · rev=" + std::to_wstring(argocd_rev_) + L"a9f · State lock: dynamodb/tfstate-lock", kGreen);
        emit(L"  24/24 hosts reachable · checkov: Passed=184 Failed=0 · git HEAD=clean", kCyan);
        return true;
    }
    if (has(L"cilium") || has(L"otel") || has(L"hubble")) {
        emit(L"Cilium 1.16.4: OK · Hubble Relay: Connected (48.2k flows/s) · OTLP Collector: 0 dropped spans", kGreen);
        emit(L"  eBPF uprobes attached: envoy-edge, ledger-engine, auth-grpc-v3, pg16-patroni", kCyan);
        return true;
    }
    if (has(L"vault") || has(L"openssl") || has(L"pkcs11") || has(L"spiffe")) {
        emit(L"Vault 1.18.2 (PKCS#11 Thales Luna HSM) · Sealed=false · Raft Leader=vault-01 · Key=v" + std::to_wstring(vault_key_ver_), kGreen);
        emit(L"  PKI pki_int_prod: " + std::to_wstring(certs_.size()) + L" active mTLS certs · OCSP Stapling=GOOD · Leases=" + std::to_wstring(vault_leases_), kCyan);
        return true;
    }
    if (has(L"bpftool") || has(L"xdp") || has(L"ethtool") || has(L"softirq") || has(L"tc ") || has(L"sysctl")) {
        emit(L"412: xdp  name xdp_ddos_scrub  tag 8f4a21c9b012e441  jited 1428B  dev eth0 (drv)", kCyan);
        emit(L"  XDP_DROP: " + std::to_wstring(xdp_drop_pkts_) + L" pkts · XDP_PASS: " + std::to_wstring(xdp_pass_pkts_) + L" pkts · 16 RSS queues balanced", kGreen);
        return true;
    }
    if (has(L"dmidecode") || has(L"lspci") || has(L"sensors") || has(L"mcelog") || has(L"ras-mc") || has(L"snmpwalk") || has(L"dmesg")) {
        emit(L"Hardware DCIM (" + std::wstring(e.region) + L" Rack R14): PDU-A 4.62kW / PDU-B 4.48kW · 0 MCE / 0 UE ECC", kGreen);
        emit(L"  Mellanox ConnectX-6 Lx 25GbE · Micron 7450 NVMe Gen4x4 · 512 GiB DDR5-4800 ECC", kCyan);
        return true;
    }
    if (has(L"systemctl") || has(L"journalctl") || has(L"iostat") || has(L"vmstat") || has(L"lsof") || has(L"ss ") || has(L"ip ") || low == L"ip" || has(L"df ") || has(L"free") || has(L"uptime") || has(L"ulimit") || has(L"systemd")) {
        emit(L"Host " + std::wstring(e.fqdn) + L" · up 142d 08:19 · load 2.14 1.98 1.76 · 0 failed systemd units", kGreen);
        emit(L"  eth0 UP " + std::wstring(e.subnet) + L".12.4/24 (25GbE) · Mem 84.2/128 GiB · nvme0n1 util 14.2% await 0.24ms", kCyan);
        return true;
    }
    return false;
}

} // namespace bosskey::win
