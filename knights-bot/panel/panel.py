"""Local-only control panel for a single Knights Fight player."""
import ctypes as ct
from wire import interfaces, choose, LABEL, channel, forward, fetch_delivery, delivery
import json
import os
import re
import subprocess as sp
import sys
import threading
from urllib.request import urlopen
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from uuid import UUID

ROOT = Path(__file__).resolve().parent
HOME = Path(os.environ['LOCALAPPDATA'])/'KnightsDuel'
NAME = 'Трапезников_ИСТ01'
HOST = '127.0.0.1:8501'
VAULT = HOME/'player.dpapi'
LOG = HOME/'matches.jsonl'
docker_path=Path(os.environ['LOCALAPPDATA'])/'Programs/DockerDesktop/resources/bin/docker.exe'
DOCKER = [str(docker_path) if docker_path.exists() else 'docker.exe','run','--rm','--log-driver','none','-i','-e','KF_PANEL=1']
IMAGE='knights-v3-panel'
LOCK = threading.RLock()
state = dict(busy=False, message='Готов к настройке', lines=[], link='', result=None, error=False)
stop = threading.Event()


class Blob(ct.Structure):
    _fields_ = [('size',ct.c_uint32),('data',ct.c_void_p)]


def dpapi(data, decrypt=False):
    buf = ct.create_string_buffer(data)
    source = Blob(len(data),ct.addressof(buf))
    out = Blob()
    fn = ct.windll.crypt32.CryptUnprotectData if decrypt else ct.windll.crypt32.CryptProtectData
    if not fn(ct.byref(source),None,None,None,None,1,ct.byref(out)):
        raise ct.WinError()
    try:
        return ct.string_at(out.data,out.size)
    finally:
        ct.windll.kernel32.LocalFree(ct.c_void_p(out.data))


def update(**kw):
    with LOCK:
        state.update(kw)


def command(mode,password='',extra=(),sock=None):
    sequence=0
    args=DOCKER+(['-e','KF_RELAY=1'] if sock is not None else [])+[IMAGE,mode]
    if mode!='list':
        args.append(NAME)
    if mode=='duel':
        args.append(extra[extra.index('--id')+1])
    if '--depth' in extra:
        args.append(extra[extra.index('--depth')+1])
    proc = sp.Popen(args,stdin=sp.PIPE,stdout=sp.PIPE,stderr=sp.STDOUT,
                    creationflags=sp.CREATE_NO_WINDOW)
    proc.stdin.write((password+'\n').encode())
    proc.stdin.close()
    lines = []
    timeout = threading.Timer(950 if mode in ('host','ranked') else 275 if mode=='duel' else 45,proc.kill)
    timeout.start()
    try:
        for data in proc.stdout:
            if data.startswith(b'PACKET '):
                sequence+=1
                delay=forward(sock,data[7:].rstrip(),NAME,sequence)
                with LOCK:
                    diag=state['diag']
                    diag.update(sent=sequence,delay=delay,peak=max(diag.get('peak',0),abs(delay)))
                continue
            line = data.decode('utf8','replace').strip()
            lines.append(line)
            if mode not in ('duel','ranked','host'):
                continue
            if line.startswith('FEED '):
                source,gap,retries=json.loads(line[5:])
                with LOCK:
                    diag=state['diag']
                    diag.update(source=source,gaps=diag.get('gaps',0)+gap,restarts=retries)
            if line.startswith('SEARCH '):
                stats=json.loads(line[7:])
                with LOCK:
                    state['diag']['search']=('Быстрый ход по позиции' if not stats else
                        f'Глубина {stats[0]} · расчётов {stats[1]} · {stats[2]} мс · {stats[3]}')
            if line.startswith('PLAN '):
                style,plan=json.loads(line[5:])
                with LOCK:
                    state['diag']['plan']=style+' → '+plan
            if line.startswith('OPEN '):
                update(message='Открыта дуэль · ID '+str(UUID(line[5:]))+' · Ждём соперника')
            if line.startswith('RIVAL '):
                update(opponent=json.loads(line[6:]))
            if line.startswith('https://knights-fight.ru/match/'):
                mid = str(UUID(line.split('/')[-1]))
                update(link='https://knights-fight.ru/match/'+mid,message='Идёт дуэль')
            elif line.startswith('RESULT '):
                update(result=json.loads(line[7:]))
            elif re.fullmatch(r'\d+ \d+ \d+ [A-Z_]+',line):
                with LOCK:
                    state['lines'].append(line)
        if proc.wait():
            if any(l.startswith('Traceback (most recent call last)') for l in lines):
                raise ValueError('Клиент прервал бой. Проверьте запись и число отправленных команд.')
            code = next((re.search(r'HTTP (\d+)',l)[1] for l in lines if re.search(r'HTTP (\d+)',l)),None)
            if code == '0':
                raise ValueError('SDK не получил HTTP-ответ арены. Проверьте доступность сайта и повторите диагностику.')
            if code == '409':
                raise ValueError('Конфликт на сервере. Проверьте, свободно ли имя или открыта ли дуэль.')
            if code in ('401','403'):
                raise ValueError('Сервер отклонил вход. Проверьте имя и пароль.')
            raise ValueError('Ошибка подключения к игре. '+('HTTP '+code if code else 'Проверьте Docker Desktop и сеть.'))
        if mode=='list':
            return [name+' '+str(UUID(mid)) for line in lines[1:] for mid,_,name in [line.partition(' ')]]
        return lines
    finally:
        timeout.cancel()
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        proc.stdout.close()


def evidence(network):
    if not network:
        return {}
    legacy=HOME/'network-history.json'
    known=json.loads(legacy.read_text('utf-8-sig')) if legacy.exists() else {}
    records={}
    for row in snapshot()['history']:
        result=row.get('result') or {}
        mode=result.get('transport')
        if result.get('network',known.get(row['link']))!=network:
            continue
        if mode in LABEL and result.get('sent') and result.get('executed') is not None:
            records.setdefault(mode,(result['executed'],result['sent']))
    return records


def docker_probe():
    times=[]
    for _ in range(2):
        start=time.monotonic()
        try:
            sp.check_output(DOCKER+[IMAGE,'list'],timeout=10,creationflags=sp.CREATE_NO_WINDOW)
            times.append(round(1000*(time.monotonic()-start)))
        except sp.SubprocessError:
            pass
    return times


def select_route(request):
    update(message='Проверяю сетевые интерфейсы…')
    routes,key=interfaces()
    if request=='auto':
        update(message='Проверяю пять способов подключения…')
        request,notes=choose(routes,evidence(key),docker_probe)
        update(diag={'checks':notes})
        if not request:
            raise ValueError('Нет подходящего маршрута. Проверьте сеть или выберите профиль вручную для тренировки.')
    return request,routes,key


def run(mode,password,depth,pairs,transport,selected='',build='v3',weapon=-1,item=-1):
    try:
        if mode=='diagnose':
            transport,routes,key=select_route('auto')
            with channel(transport,routes) as sock:
                update(diag={**state['diag'],'route':route_label(sock,transport)},message='Проверяю API из Docker…')
            command('list')
            update(message='Выбран профиль «'+LABEL[transport]+'». API доступен. Выполнение команд проверяется в бою.')
            return
        if mode=='local':
            update(message='Локальные бои')
            output=sp.check_output(DOCKER+[IMAGE,'demo',str(depth)],timeout=35,creationflags=sp.CREATE_NO_WINDOW)
            update(lines=output.decode().splitlines(),message='Локальный бой завершён')
            return
        if mode=='list':
            lines = command('list')
            update(lines=lines,message='Открытых дуэлей: '+str(len(lines)))
            return
        if mode in ('register','login'):
            encrypted = dpapi(password.encode())
            if mode=='register':
                update(message='Регистрация бойца')
                command('register',password)
            else:
                update(message='Проверка входа')
                command('login',password)
            with VAULT.open('xb') as f:
                f.write(encrypted)
            if mode=='login':
                update(message='Вход подтверждён')
                return
        else:
            password = ''
        stop_at=time.monotonic()+(1800 if mode=='wait' else 0)
        while mode not in ('ranked','host'):
            update(message='Проверяю открытые дуэли')
            available = []
            for line in command('list'):
                fighter,sep,mid = line.rpartition(' ')
                if sep and fighter!=NAME and (not selected or mid==selected):
                    available.append((fighter,str(UUID(mid))))
            if stop.is_set():
                update(message='Поиск отменён')
                return
            if available:
                break
            left=stop_at-time.monotonic()
            if left<=0:
                update(message='Нет открытых дуэлей. Поиск завершён.')
                return
            until=time.strftime('%H:%M:%S',time.localtime(time.time()+left))
            update(message='Жду одну открытую дуэль до '+until+' · '+transport)
            if stop.wait(min(45,left)):
                update(message='Поиск отменён')
                return
        with LOCK:
            if stop.is_set() or (mode=='wait' and time.monotonic()>stop_at):
                update(message='Поиск завершён')
                return
            update(mode='duel')
        queue=mode if mode in ('host','ranked') else 'duel'
        extra=['--depth',str(depth),'--build',build]
        if queue=='duel':
            opponent,mid = available[0]
            extra+=['--id',mid,'--opponent',opponent]
            update(message='Вход в дуэль с '+opponent,opponent=opponent)
        else:
            update(message='Рейтинговый подбор' if queue=='ranked' else 'Создание дуэли',opponent='—')
        try:
            password=dpapi(VAULT.read_bytes(),True).decode()
            if queue in ('ranked','host'):
                command('list')
            transport,routes,key=select_route(transport)
            with channel(transport,routes) as sock:
                update(diag={**state['diag'],'route':route_label(sock,transport)})
                command(queue,password,extra,sock)
            if state['result'] and state['link']:
                details={}
                for _ in range(3):
                    try:
                        details=fetch_delivery(state['link'].split('/')[-1],NAME)
                    except (OSError,ValueError,KeyError):
                        pass
                    if details.get('executed',0)+details.get('waits',0)>=state['result']['turn']:
                        break
                    time.sleep(.6)
                update(result=dict(state['result'],transport=transport,network=key,**details))
            if not state['result']:
                raise ValueError('Результат не получен. Проверьте повтор на сайте.')
            if state['result'].get('executed')==0 and state['result'].get('sent'):
                update(message='Сервер не выполнил ни одной команды. Проверьте сеть перед рейтинговым боем.',error=True)
            else:
                update(message='Дуэль завершена')
        finally:
            if state['link']:
                row = dict(date=time.strftime('%d.%m.%Y %H:%M'),opponent=state['opponent'],queue=queue,build=build,depth=depth,
                           link=state['link'],result=state['result'],lines=state['lines'],diag=state['diag'])
                with LOG.open('a',encoding='utf8') as f:
                    f.write(json.dumps(row)+'\n')
    except ValueError as exc:
        update(message=str(exc),error=True)
    except Exception as exc:
        update(message='Не удалось выполнить операцию. Проверьте Docker Desktop и профиль Windows. '+type(exc).__name__,error=True)
    finally:
        update(busy=False)


def route_label(sock,transport):
    if sock is None:
        return 'Docker · отправка UDP из SDK'
    ip,port=sock.getsockname()
    host,target=sock.getpeername()
    return f'{LABEL[transport]} · {ip}:{port} → {host}:{target} UDP'


def archived_results():
    # Preserve the original journal even if the client crashed mid-match.
    results={}
    for path in [ROOT/'first-match.json', *ROOT.glob('duel-*.json')]:
        try:
            frames=json.loads(path.read_text('utf-8-sig'))
            final=frames[-1]['state']
            mine,other=final['fighter1'],final['fighter2']
            if other['name']==NAME:
                mine,other=other,mine
            if mine['name']==NAME and final['status']=='Finished':
                results[str(UUID(final['matchId']))]=dict(
                    hp=mine['hitPoints'],enemy=other['hitPoints'],turn=final['turnNumber'],
                    weapon=mine['mainWeapon'].upper(),**delivery(frames,NAME))
        except (OSError,ValueError,TypeError,KeyError,IndexError):
            continue
    return results


ARCHIVE=archived_results()


def snapshot():
    with LOCK:
        history = []
        if LOG.exists():
            for line in LOG.read_text('utf8').splitlines():
                try:
                    row = json.loads(line)
                    sent=len(row.pop('lines',[]))
                    archived=ARCHIVE.get(row['link'].split('/')[-1])
                    if archived:
                        row['result']={**(row.get('result') or {'sent':sent}),**archived}
                    history.append(row)
                except ValueError:
                    pass
        return dict(state,lines=list(state['lines']),name=NAME,registered=VAULT.exists(),
                    history=history[::-1])


class Handler(BaseHTTPRequestHandler):
    def log_message(self,*args):
        pass

    def send_data(self,data,code=200,kind='application/json'):
        if not isinstance(data,bytes):
            data=json.dumps(data).encode()
        self.send_response(code)
        self.send_header('Content-Type',kind+'; charset=utf-8')
        self.send_header('Content-Length',str(len(data)))
        self.send_header('Cache-Control','no-store')
        self.send_header('X-Content-Type-Options','nosniff')
        self.send_header('Content-Security-Policy',"default-src 'self'; style-src 'self' 'unsafe-inline'; script-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.headers.get('Host')!=HOST:
            return self.send_data({},403)
        if self.path=='/status':
            return self.send_data(snapshot())
        if self.path=='/lobby':
            try:
                with urlopen('https://knights-fight.ru/api/lobby/status',timeout=6) as r:
                    players=json.load(r)['players']
                with urlopen('https://knights-fight.ru/api/duel',timeout=6) as r:
                    duels=json.load(r)
                return self.send_data(dict(players=players,duels=duels))
            except (OSError,ValueError,KeyError):
                return self.send_data({},502)
        if self.path=='/':
            return self.send_data((ROOT/'panel.html').read_bytes(),kind='text/html')
        if self.path=='/replay':
            path=HOME/'local.html'
            return self.send_data((path if path.exists() else ROOT/'replay.html').read_bytes(),kind='text/html')
        self.send_data({},404)

    def do_POST(self):
        mode=self.path[1:]
        if (self.headers.get('Host')!=HOST or self.headers.get('Origin')!='http://'+HOST
                or self.headers.get('Content-Type')!='application/json'):
            return self.send_data({},403)
        try:
            n=int(self.headers.get('Content-Length','0'))
            if not 0<n<=4096 or mode not in ('register','login','duel','wait','local','list','stop','ranked','host','diagnose'):
                raise ValueError()
            data=json.loads(self.rfile.read(n))
            selected=str(UUID(str(data['id']))) if mode=='duel' and data.get('id') else ''
            password=data.get('password','')
            transport=data.get('transport','auto')
            if transport!='auto' and transport not in LABEL:
                raise ValueError()
            build=data.get('build','v3')
            weapon,item=int(data.get('weapon',-1)),int(data.get('item',-1))
            if build!='v3' or weapon not in range(-1,3) or item not in range(-1,3):
                raise ValueError()
            depth=int(data.get('depth',2))
            pairs=int(data.get('pairs',5))
            if depth not in range(1,11) or (depth>3 and build not in ("v3","v4","v5")) or not 1<=pairs<=100:
                raise ValueError()
            if mode in ('register','login') and (not password or any(c in password for c in '\0\r\n')
                                                 or password!=data.get('confirm')):
                raise ValueError()
        except (ValueError,TypeError,AttributeError):
            return self.send_data(dict(error='Проверьте поля и совпадение паролей.'),400)
        with LOCK:
            if mode=='stop' and state.get('mode') in ('local','wait'):
                stop.set()
                return self.send_data({})
            if (state['busy'] or mode=='stop' or (mode in ('duel','wait','host','ranked') and not VAULT.exists())
                    or (mode in ('register','login') and VAULT.exists())):
                return self.send_data(dict(error='Обновите страницу и проверьте состояние бойца.'),409)
            stop.clear()
            update(busy=True,build=build,mode=mode,lines=[],diag={},message='Запуск…',error=False,result=None,link='')
            threading.Thread(target=run,args=(mode,password,depth,pairs,transport,selected,build,weapon,item),daemon=True).start()
        self.send_data({},202)


if __name__=='__main__':
    HOME.mkdir(exist_ok=True)
    if VAULT.exists():
        update(message='Готов к дуэли')
    server=ThreadingHTTPServer(('127.0.0.1',8501),Handler)
    print('http://'+HOST,flush=True)
    if '--open' in sys.argv:
        import webbrowser
        webbrowser.open('http://'+HOST)
    server.serve_forever()



