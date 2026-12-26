"""Forward only SDK-produced commands over a single Windows socket."""
import json
import socket
import struct
import time
import subprocess as sp
from contextlib import contextmanager
from uuid import UUID
from urllib.request import urlopen

SERVER = '109.172.87.217'
PORT = 5050
IP_UNICAST_IF = getattr(socket, 'IP_UNICAST_IF', 31)
ACTIONS = {'move','turn left','turn right','hit_main','hit_off'}


LABEL={'wifi':'Дом · Wi-Fi','vpn':'Университет · Happ',
       'ethernet':'Ethernet','windows':'Windows · системный маршрут','docker':'Docker · SDK'}


def interfaces():
    import hashlib
    script = """
    [Console]::OutputEncoding=[Text.Encoding]::UTF8
    $routes=Get-NetRoute -AddressFamily IPv4 -DestinationPrefix '0.0.0.0/0'
    $wifi=@(Get-NetAdapter -Physical | Where-Object {
        $_.Status -eq 'Up' -and $_.MediaType -eq 'Native 802.11' -and $_.ifIndex -in $routes.ifIndex
    } | ForEach-Object { $_.ifIndex })
    $lan=@(Get-NetAdapter -Physical | Where-Object {
        $_.Status -eq 'Up' -and $_.MediaType -eq '802.3' -and $_.ifIndex -in $routes.ifIndex
    } | ForEach-Object { $_.ifIndex })
    $rows=Get-NetIPAddress -AddressFamily IPv4 -AddressState Preferred | Where-Object {
        !$_.SkipAsSource -and ($_.InterfaceIndex -in $lan -or $_.InterfaceIndex -in $wifi -or $_.InterfaceAlias -eq 'happ-xray')
    } | ForEach-Object {
        $i=$_.InterfaceIndex
        $kind=if ($i -in $wifi) {'wifi'} elseif ($i -in $lan) {'ethernet'} else {'vpn'}
        $net=if ($kind -ne 'vpn') {(Get-NetConnectionProfile -InterfaceIndex $i -ErrorAction SilentlyContinue).Name}
        [pscustomobject]@{kind=$kind;idx=$i;ip=$_.IPAddress;net=$net}
    }
    ConvertTo-Json -InputObject @($rows) -Compress
    """
    raw=sp.check_output(['powershell.exe','-NoProfile','-Command',script],
                        creationflags=sp.CREATE_NO_WINDOW,timeout=15)
    rows=json.loads(raw.decode('utf-8-sig'))
    routes={}
    for mode in LABEL:
        matches=[r for r in rows if r['kind']==mode]
        if len(matches)==1:
            routes[mode]=(matches[0]['idx'],matches[0]['ip'])
    network=next((r['net'] for r in rows if r['kind'] in routes and r['net']),None)
    key=hashlib.sha256(str(network).encode()).hexdigest() if network else None
    if 'ethernet' in routes:
        key=hashlib.sha256(json.dumps(sorted(str(r['net']) for r in rows if r['net'])).encode()).hexdigest() if network else None
    return routes,key


def pin(sock,endpoint):
    index,address=endpoint
    sock.setsockopt(socket.IPPROTO_IP,IP_UNICAST_IF,struct.pack('!I',index))
    if sock.getsockopt(socket.IPPROTO_IP,IP_UNICAST_IF)!=index:
        raise ValueError('Не удалось закрепить сетевой интерфейс')
    sock.bind((address,0))


@contextmanager
def channel(mode,routes=None):
    if mode=='docker':
        yield None
        return
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
        if mode in LABEL and mode!='windows':
            if routes is None:
                routes,_=interfaces()
            if mode not in routes:
                raise ValueError(LABEL[mode]+' · нет однозначного активного интерфейса')
            pin(sock,routes[mode])
        elif mode!='windows':
            raise ValueError('Неизвестный способ отправки')
        sock.connect((SERVER,PORT))
        if mode!='windows' and sock.getsockname()[0]!=routes[mode][1]:
            raise ValueError('Сетевой адрес изменился')
        yield sock


def probe(mode,routes):
    import ssl
    with channel(mode,routes):
        pass  # No unsigned datagrams to the game.
    ctx=ssl.create_default_context()
    times=[]
    for _ in range(2):
        try:
            with socket.socket() as sock:
                sock.settimeout(3)
                if mode!='windows':
                    pin(sock,routes[mode])
                start=time.monotonic()
                sock.connect((SERVER,443))
                with ctx.wrap_socket(sock,server_hostname='knights-fight.ru'):
                    times.append(round(1000*(time.monotonic()-start)))
        except OSError:
            continue
    return times


def choose(routes,history,docker_probe=None):
    from concurrent.futures import ThreadPoolExecutor
    scores={}
    notes=[]
    with ThreadPoolExecutor(max_workers=len(LABEL)) as pool:
        tests={m:pool.submit(probe,m,routes) for m in LABEL if m!='docker'}
        if docker_probe:
            tests['docker']=pool.submit(docker_probe)
        alias=None
        try:
            with channel('windows',routes) as sock:
                alias=next((m for m,(_,ip) in routes.items() if ip==sock.getsockname()[0]),None)
        except OSError:
            pass
        for m,test in tests.items():
            try:
                times=test.result()
            except (OSError,ValueError,sp.SubprocessError):
                notes.append(LABEL[m]+' · маршрут недоступен')
                continue
            last=history.get(m)
            if m=='windows' and alias:
                if not last or last[0]>0:
                    last=history.get(alias,last)
            note=LABEL[m]+f' · TLS {len(times)}/2'
            if m=='windows' and alias:
                note+=' · через '+LABEL[alias]
            if times:
                ms=round(sum(times)/len(times))
                note+=f' · {ms} мс'
                if last is None or last[0]>0:
                    scores[m]=(last is not None,len(times),last[0]/max(last[1],1) if last else 0,-ms,m=='vpn')
            if last:
                note+=f' · выполнено в прошлом бою {last[0]}/{last[1]}'
            notes.append(note)
    return max(scores,key=scores.get) if scores else None,notes


def forward(sock,payload,name,seq):
    if not sock or len(payload)>1024:
        raise ValueError('Неожиданный пакет')
    msg=json.loads(payload)
    if (set(msg)!={'cmd','v','n','seq','ts','otp'} or msg['v']!=1 or msg['n']!=name
            or msg['seq']!=seq or msg['cmd'] not in ACTIONS or not isinstance(msg['ts'],int)
            or not isinstance(msg['otp'],str) or not msg['otp'].isdigit()):
        raise ValueError('Неверные поля команды')
    if sock.send(payload)!=len(payload):
        raise ValueError('Команда не отправлена')
    return round(time.time()*1000)-msg['ts']


def delivery(frames,name):
    commands=[]
    for frame in frames:
        if frame.get('kind')!='turn':
            continue
        actor=next((frame['state'][key] for key in ('fighter1','fighter2')
                    if frame['state'][key]['name']==name),None)
        if not actor:
            continue
        for event in frame['events']:
            if event['eventType']=='ActionPopped' and event['subjectId']==actor['id']:
                commands.append(event['description'].split()[-1])
                break
    if not commands:
        return {}
    return dict(executed=len(commands)-commands.count('Wait'),waits=commands.count('Wait'))


def fetch_delivery(mid,name):
    with urlopen(f'https://knights-fight.ru/api/match/{UUID(mid)}/history',timeout=8) as response:
        return delivery(json.load(response),name)


