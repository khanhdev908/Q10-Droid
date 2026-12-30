# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
"""`bb2droid easy`: the whole installation of a Q10-Droid release for somebody who has never used a terminal (fork).

What the launchers at the top of a Q10-Droid zip run. It is `go --storage emmc` (go.py) with every check and every step of
it, and in front of that:
  - plain words, in Korean on a Korean computer and in English elsewhere (Q10_LANG=ko|en chooses). What `go` says in
    detail goes into a text file beside the logs instead of the window;
  - the key: looked for beside the launcher and in the usual folders under the name AutoRoot gives it, else asked for
    once. ssh refuses a key file that others may read, which every downloaded file is, so the file is copied into the
    configuration folder with mode 600 and that copy is used. Its contents are shown and sent nowhere;
  - the GPU driver, which no release carries: fetched as gpudriver.py does it, and put into copies of the vendor images
    in the cache. The files of the zip stay as they are;
  - the model: a Q10-Droid kernel starts on a BlackBerry Q10 only, so another phone is refused before anything is written;
  - after a passed rehearsal the chooser's dialog at the start of BB10 is turned on, with Android after its countdown.

Exit status as for go: 0 done, 3 stopped or refused, 4 a step failed.
"""
import argparse
import hashlib
import json
import locale
import os
import re
import shutil
import sys
import time

from . import driverplaces, go, gpudriver, guide, package, transport
from .transport import Refusal

KEY_NAMES = ('id_rsa4x', 'id_rsa4x.txt', 'bb10_rsa')
PROGRESS = re.compile(r'\s*(system|vendor): (\d+) of (\d+) MiB in place')
STAGE_ORDER = ('release', 'key', 'phone', 'plan', 'install', 'rehearsal', 'handoff')

TEXT = {
    'en': {
        'title': 'Q10-Droid - Android for the BlackBerry Q10',
        'intro': ('Before you begin:',
                  '  [ ] BlackBerry Q10 (SQN100-3) with BB10 10.3.3.3216, rooted with AutoRoot',
                  '  [ ] battery at 30% or more, about 9 GB free on the phone',
                  '  [ ] USB cable connected, BB10 on the screen and unlocked',
                  '  [ ] this computer is online',
                  'BB10 and your files in it are kept. A microSD card is not needed.'),
        'enter': 'Press Enter to begin. To stop, close this window.',
        'release': 'Checking the downloaded files',
        'key': 'The key of your rooted phone',
        'phone': 'Connecting to the phone',
        'plan': 'Checking the phone (nothing is changed yet)',
        'install': 'Installing (about 1 hour the first time)',
        'rehearsal': 'Test run (up to 10 minutes)',
        'handoff': 'Starting Android (5 to 15 minutes)',
        'driver': 'Preparing the graphics driver ...',
        'key-ask': ('Drag the key file you used for rooting into this window and press Enter.',
                    '(If you kept AutoRoot\'s own key, it is the file id_rsa4x from the AutoRoot page.)'),
        'key-pub': 'That is the public key (.pub). The file without .pub is needed.',
        'key-none': 'There is no such file. Please try again.',
        'key-ok': 'Key found.',
        'no-usb': ('The phone is not connected yet.',
                   '  - Plug in the USB cable. If the computer asks whether to allow the accessory, choose Allow.',
                   '  - Try another cable or USB port if nothing happens.'),
        'no-answer': ('The phone is connected but does not answer yet.',
                      '  - Unlock the phone.',
                      '  - If it still does not answer, open BlackBerry World once and wait a minute.'),
        'locked': ('The phone is locked. Please unlock it and keep its screen on.',),
        'found': 'The phone answers.',
        'waiting': '  Waiting. This goes on by itself.',
        'model': 'This is not a BlackBerry Q10 SQN100-3, the only model Q10-Droid supports. Nothing was changed.',
        'model-unknown': 'The model of this phone could not be read, so nothing was changed.',
        'new': ('Android will be installed on the phone\'s internal storage.', '  - BB10 and its files are kept.',
                '  - Do not unplug the cable, and leave the phone unlocked.'),
        'update': ('Q10-Droid is on this phone already. It will be updated.',
                   '  - Your apps and files in Android are kept, and so is BB10.'),
        'same': ('This version is installed already. Android will be started.',),
        'erase': 'ATTENTION: the apps and files in Android are erased.',
        'go': 'Press Enter to continue. To stop, type n and press Enter.',
        'stopped-by-you': 'Stopped. Nothing was changed.',
        'busy': '  Still working. Keep the phone connected and unlocked.',
        'over': '  BB10 has handed over to Android: look at the phone. This window checks for 10 minutes that it stays so.\n'
                '  If Android is already on, you can use the phone and close this window.',
        'start': ('The phone\'s screen changes in a few minutes. Do not touch the phone and do not take out the battery.',),
        'done': ('Finished. The setup of Android appears on the phone within a few minutes.', '',
                 'From now on:',
                 '  - When the phone is switched on, BB10 starts first. Unlock it, and Android follows by itself.',
                 '  - To stay in BB10, choose "Stay on BB10" during the countdown.',
                 '  - To go back from Android to BB10, restart the phone.',
                 '  - Do not rely on this phone for emergency calls.'),
        'fail': 'The installation stopped.',
        'safe': 'BB10 is still there. If the phone shows nothing, hold the power key for 15 seconds.',
        'again': 'Open this installer again: it goes on where it stopped.',
        'details': 'Details: %s',
        'why': {
            'release': 'A downloaded file is damaged or missing. Unzip the download again, or download it again.',
            'battery': 'The battery is below 30%. Charge the phone and try again.',
            'space': 'There is not enough free space on the phone. About 9 GB are needed: delete some files in BB10.',
            'autoroot': 'This phone is not rooted with AutoRoot yet. See step 1 of the guide.',
            'firmware': 'Only BB10 10.3.3.3216 is supported. The version is under Settings, About.',
            'gpu-driver': 'The graphics driver could not be downloaded. Check the internet connection.',
            'no-phone': 'The phone did not answer. Connect it, unlock it and try again.',
            'transport': 'The connection to the phone was lost. Check the cable and unlock the phone.',
            'lock': 'An earlier run was interrupted and left its lock on the phone.',
            'rehearsal': 'The test run did not pass, so Android was not started.',
            'interrupted': 'You stopped the installation.',
            'space-here': 'This computer needs about 5 GB of free space.',
        },
    },
    'ko': {
        'title': 'Q10-Droid - 블랙베리 Q10용 안드로이드',
        'intro': ('시작하기 전에 확인합니다.',
                  '  [ ] 블랙베리 Q10(SQN100-3), BB10 10.3.3.3216, AutoRoot로 루팅된 상태',
                  '  [ ] 배터리 30% 이상, 폰의 남은 공간 약 9GB',
                  '  [ ] USB 케이블로 연결하고, BB10 화면의 잠금을 푼 상태',
                  '  [ ] 이 컴퓨터가 인터넷에 연결된 상태',
                  'BB10과 그 안의 파일은 그대로 남습니다. SD카드는 필요하지 않습니다.'),
        'enter': '시작하려면 Enter를 누릅니다. 그만두려면 이 창을 닫습니다.',
        'release': '내려받은 파일을 확인합니다',
        'key': '루팅한 폰의 열쇠를 확인합니다',
        'phone': '폰에 연결합니다',
        'plan': '폰 상태를 확인합니다(아직 아무것도 바꾸지 않습니다)',
        'install': '설치합니다(처음에는 약 1시간 걸립니다)',
        'rehearsal': '시험 실행을 합니다(최대 10분)',
        'handoff': '안드로이드를 시작합니다(5~15분)',
        'driver': '그래픽 드라이버를 준비합니다 ...',
        'key-ask': ('루팅할 때 쓴 열쇠 파일을 이 창으로 끌어다 놓고 Enter를 누릅니다.',
                    '(AutoRoot의 기본 열쇠를 그대로 썼다면 AutoRoot 페이지에서 받는 id_rsa4x 파일입니다.)'),
        'key-pub': '공개 열쇠(.pub)입니다. .pub이 붙지 않은 파일이 필요합니다.',
        'key-none': '그런 파일이 없습니다. 다시 시도합니다.',
        'key-ok': '열쇠를 찾았습니다.',
        'no-usb': ('폰이 아직 연결되지 않았습니다.',
                   '  - USB 케이블을 꽂습니다. 컴퓨터가 액세서리 연결을 허용할지 물으면 "허용"을 누릅니다.',
                   '  - 반응이 없으면 다른 케이블이나 다른 USB 단자를 써 봅니다.'),
        'no-answer': ('폰이 연결되었지만 아직 응답하지 않습니다.',
                      '  - 폰의 잠금을 풉니다.',
                      '  - 그래도 응답이 없으면 BlackBerry World를 한 번 열고 1분쯤 기다립니다.'),
        'locked': ('폰이 잠겨 있습니다. 잠금을 풀고 화면을 켜 둡니다.',),
        'found': '폰이 응답합니다.',
        'waiting': '  기다리는 중입니다. 연결되면 저절로 진행합니다.',
        'model': '블랙베리 Q10 SQN100-3이 아닙니다. Q10-Droid는 이 모델만 지원하므로 아무것도 바꾸지 않았습니다.',
        'model-unknown': '폰의 기종을 읽지 못했으므로 아무것도 바꾸지 않았습니다.',
        'new': ('폰의 내장 저장소에 안드로이드를 설치합니다.', '  - BB10과 그 안의 파일은 그대로 남습니다.',
                '  - 케이블을 뽑지 말고, 폰의 잠금을 푼 채로 둡니다.'),
        'update': ('이 폰에는 Q10-Droid가 이미 있습니다. 새 버전으로 업데이트합니다.',
                   '  - 안드로이드의 앱과 파일, BB10은 그대로 남습니다.'),
        'same': ('이 버전이 이미 설치되어 있습니다. 안드로이드를 시작합니다.',),
        'erase': '주의: 안드로이드의 앱과 파일이 지워집니다.',
        'go': '계속하려면 Enter를 누릅니다. 그만두려면 n을 입력하고 Enter를 누릅니다.',
        'stopped-by-you': '중단했습니다. 아무것도 바꾸지 않았습니다.',
        'busy': '  진행 중입니다. 폰을 연결하고 잠금을 푼 채로 둡니다.',
        'over': '  BB10에서 안드로이드로 넘어갔습니다. 폰 화면을 확인합니다. 이 창은 10분 동안 이상이 없는지 지켜봅니다.\n'
                '  안드로이드가 이미 켜졌으면 폰을 쓰고 이 창을 닫아도 됩니다.',
        'start': ('몇 분 뒤 폰 화면이 바뀝니다. 그동안 폰을 만지거나 배터리를 빼지 않습니다.',),
        'done': ('끝났습니다. 몇 분 안에 폰에 안드로이드 첫 설정 화면이 나옵니다.', '',
                 '앞으로는 이렇게 씁니다.',
                 '  - 폰을 켜면 BB10이 먼저 켜집니다. 잠금을 풀면 안드로이드로 저절로 넘어갑니다.',
                 '  - BB10을 쓰려면 카운트다운 중에 "Stay on BB10"을 누릅니다.',
                 '  - 안드로이드에서 BB10으로 돌아가려면 폰을 다시 시작합니다.',
                 '  - 긴급 전화용으로 이 폰에 의지하면 안 됩니다.'),
        'fail': '설치가 중단되었습니다.',
        'safe': 'BB10은 그대로 있습니다. 폰 화면에 아무것도 없으면 전원 버튼을 15초 동안 누릅니다.',
        'again': '이 설치 프로그램을 다시 열면 멈춘 곳부터 이어서 진행합니다.',
        'details': '자세한 기록: %s',
        'why': {
            'release': '내려받은 파일이 손상되었거나 빠졌습니다. 압축을 다시 풀거나 파일을 다시 내려받습니다.',
            'battery': '배터리가 30%보다 적습니다. 충전한 뒤 다시 시도합니다.',
            'space': '폰의 남은 공간이 부족합니다. 약 9GB가 필요하므로 BB10에서 파일을 지웁니다.',
            'autoroot': '아직 AutoRoot로 루팅되지 않은 폰입니다. 설명서의 1단계를 먼저 합니다.',
            'firmware': 'BB10 10.3.3.3216만 지원합니다. 버전은 설정 > 정보에 나옵니다.',
            'gpu-driver': '그래픽 드라이버를 내려받지 못했습니다. 인터넷 연결을 확인합니다.',
            'no-phone': '폰이 응답하지 않았습니다. 폰을 연결하고 잠금을 푼 뒤 다시 시도합니다.',
            'transport': '폰과의 연결이 끊어졌습니다. 케이블을 확인하고 잠금을 풉니다.',
            'lock': '이전 설치가 도중에 끊기면서 폰에 잠금 표시가 남았습니다.',
            'rehearsal': '시험 실행을 통과하지 못해 안드로이드를 시작하지 않았습니다.',
            'interrupted': '설치를 직접 중단했습니다.',
            'space-here': '이 컴퓨터에 약 5GB의 남은 공간이 필요합니다.',
        },
    },
}


def language():
    chosen = os.environ.get('Q10_LANG', '')
    if chosen in TEXT:
        return chosen
    names = [os.environ.get(name, '') for name in ('LC_ALL', 'LC_MESSAGES', 'LANG')]
    try:
        names.append(locale.getlocale()[0] or '')
        if os.name == 'nt':
            import ctypes
            names.append(locale.windows_locale.get(ctypes.windll.kernel32.GetUserDefaultUILanguage(), ''))
        elif sys.platform == 'darwin':
            import subprocess
            answer = subprocess.run(['defaults', 'read', '-g', 'AppleLanguages'], stdout=subprocess.PIPE,
                                    stderr=subprocess.DEVNULL, timeout=5, check=False).stdout.decode('utf-8', 'replace')
            names.insert(0, (re.findall(r'[a-z]{2}', answer) or [''])[0])
    except (OSError, ValueError, AttributeError):
        pass
    return 'ko' if any(name.lower().startswith(('ko', 'korean')) for name in names) else 'en'


class Screen:
    """What the person sees (tell, ask), and the text file that takes what `go` says (say)."""

    def __init__(self, config_dir):
        folder = os.path.join(config_dir, 'logs')
        os.makedirs(folder, mode=0o700, exist_ok=True)
        self.path = os.path.join(folder, 'easy-%s.txt' % time.strftime('%Y%m%d-%H%M%S'))
        self.file = open(self.path, 'w', encoding='utf-8')
        self.bar = False
        self.shown = clock()

    def say(self, text):
        self.file.write(str(text) + '\n')
        self.file.flush()
        found = PROGRESS.match(str(text))
        if found:
            done, total = int(found.group(2)), int(found.group(3))
            part = done * 20 // max(total, 1)
            sys.stdout.write('\r  %-6s [%s%s] %3d%%' % (found.group(1), '#' * part, '.' * (20 - part),
                                                      done * 100 // max(total, 1)))
            sys.stdout.flush()
            self.bar, self.shown = True, clock()

    def tell(self, *lines):
        if self.bar:
            sys.stdout.write('\n')
            self.bar = False
        for line in lines:
            self.file.write('| ' + line + '\n')
            print(line)
        sys.stdout.flush()
        self.file.flush()
        self.shown = clock()

    def ask(self):
        sys.stdout.write('> ')
        sys.stdout.flush()
        line = sys.stdin.readline()
        return None if not line else line.rstrip('\r\n')


def clock():
    return time.monotonic()


def run(options, config_dir, here, ui=None):
    screen = ui or Screen(config_dir)
    values = dict(vars(options))
    values.update(storage='emmc', flavour='dev', command='go')
    try:
        return Easy(argparse.Namespace(**values), config_dir, here, screen, []).run()
    finally:
        if ui is None:
            screen.file.close()


class Easy(go.Go):
    def __init__(self, options, config_dir, here, ui, words):
        go.Go.__init__(self, options, config_dir, here, ui, words)
        self.text = TEXT[language()]

    def tell(self, name, *more):
        lines = self.text[name]
        self.ui.tell(*((lines,) if isinstance(lines, str) else lines), *more)

    # ---- the stages, as numbered headings ----
    def enter(self, stage):
        go.Go.enter(self, stage)
        if stage in STAGE_ORDER:
            self.ui.tell('', '[%d/%d] %s' % (STAGE_ORDER.index(stage) + 1, len(STAGE_ORDER), self.text[stage]))
        if stage == 'handoff':
            self.tell('start')

    def steps(self):
        self.ui.tell('', self.text['title'], '=' * 44)
        self.tell('intro', '')
        self.tell('enter')
        if self.ui.ask() is None:
            return 3
        return go.Go.steps(self)

    def run(self):
        status = go.Go.run(self)
        if status == 0 and not self.options.dry_run:
            self.ui.tell('')
            self.tell('done')
        self.ui.tell('', self.text['details'] % getattr(self.ui, 'path', '-'))
        return status

    def stopped(self, word, problem):
        go.Go.stopped(self, word, problem)
        why = getattr(problem, 'why', 'interrupted')
        known = self.text['why'].get({'emmc-space': 'space'}.get(why, why))
        self.ui.tell('', self.text['fail'], '  ' + (known or str(problem)))
        self.ui.tell('  ' + self.text['safe'], '  ' + self.text['again'])

    # ---- release and driver ----
    def choose_release(self):
        given = self.options.release
        if not given:
            given = self.options.release = go.find_release(self.here, os.getcwd())[0]
        if os.path.isdir(given):
            if os.path.basename(os.path.abspath(given)) == package.RELEASE:
                package.check_folder(os.path.dirname(os.path.abspath(given)), self.ui.say)
            self.options.release = with_driver(given, self.cache, self.ui.say,
                                               lambda: self.ui.tell('  ' + self.text['driver']))
        go.Go.choose_release(self)
        self.guide.key = self.key

    # ---- key ----
    def key(self):
        if os.environ.get('BB2DROID_SSH') or self.options.ssh_key:
            return True
        known = transport.read_config(self.config_dir).get('ssh_key')
        if known and os.path.isfile(os.path.expanduser(known)):
            self.ui.tell('  ' + self.text['key-ok'])
            return True
        top = os.path.dirname(self.here)
        home = os.path.expanduser('~')
        for folder in (top, os.getcwd(), os.path.join(home, 'Downloads'), os.path.join(home, '.ssh'),
                       os.path.join(home, 'Desktop')):
            for name in KEY_NAMES:
                if os.path.isfile(os.path.join(folder, name)):
                    return self.take_key(os.path.join(folder, name))
        self.tell('key-ask')
        for _attempt in range(5):
            answer = self.ui.ask()
            if answer is None or not answer.strip():
                return False
            path = answer.strip().strip('"\'') if os.name == 'nt' else guide.clean_path(answer)
            path = os.path.abspath(os.path.expanduser(path))
            if path.endswith('.pub'):
                self.tell('key-pub')
            elif not os.path.isfile(path):
                self.tell('key-none')
            else:
                return self.take_key(path)
        return False

    def take_key(self, path):
        os.makedirs(self.config_dir, mode=0o700, exist_ok=True)
        own = os.path.join(self.config_dir, 'phone-key')
        if os.path.lexists(own):
            os.unlink(own)
        with open(path, 'rb') as source:
            data = source.read(65536)
        with os.fdopen(os.open(own, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, 'O_BINARY', 0), 0o600), 'wb') as new:
            new.write(data)
        guide.remember_key(self.config_dir, own)
        self.ui.tell('  ' + self.text['key-ok'])
        return True

    # ---- phone ----
    def wait_help(self, state, lines):
        self.say(*lines)
        self.tell(state if state in self.text else 'no-answer', self.text['waiting'])

    def wait_phone(self, tag, ready=None, waiting=None):
        go.Go.wait_phone(self, tag, ready, waiting)
        self.ui.tell('  ' + self.text['found'])

    def check_storage(self):
        model = (self.phone.must(go.STEP, 'model').first('model') or {}).get('model', 'unknown')
        if model != 'q10':
            raise Refusal('model', self.text['model' if model == 'other' else 'model-unknown'])
        go.Go.check_storage(self)

    def confirm(self):
        kind = self.kind()
        self.ui.tell('')
        self.tell('same' if kind.startswith('nothing') else 'update' if kind == 'UPDATE' else 'new')
        if self.dry.emmc_erases:
            self.tell('erase')
        wanted = self.phrases()
        if wanted:                      # nothing a published Q10-Droid release asks for; shown as go shows it
            for lines, phrase in wanted:
                self.ui.tell(*lines, phrase)
                if self.ui.ask() != phrase:
                    return False
                self.typed.phrases.add(phrase)
        else:
            self.ui.tell('')
            self.tell('go')
            answer = self.ui.ask()
            if answer is None or answer.strip().lower() not in ('', 'y', 'yes'):
                self.tell('stopped-by-you')
                return False
        return True

    def say(self, *lines):
        go.Go.say(self, *lines)
        if not self.handed and clock() - getattr(self.ui, 'shown', clock()) > 60:
            self.tell('busy')

    def android(self):
        self.tell('over')
        return go.Go.android(self)

    def rehearse(self):
        go.Go.rehearse(self)
        self.phone.must(go.STEP, 'auto')


# ---- the driver ----
def _sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as source:
        for part in iter(lambda: source.read(1 << 22), b''):
            digest.update(part)
    return digest.hexdigest()


def _place(source, target):
    try:
        os.link(source, target)
    except OSError:
        shutil.copyfile(source, target)


def with_driver(folder, cache, say, notice):
    """The release folder to install from: `folder` itself when its vendor images have no places for the driver, else a
    folder of the cache with the driver in copies of them. Raises Refusal."""
    folder = os.path.abspath(folder)
    description_path = os.path.join(folder, 'release.json')
    if not os.path.isfile(description_path):
        return folder
    before = _sha256(description_path)
    target = os.path.join(cache, 'with-driver', before[:16])
    if os.path.isfile(os.path.join(target, 'release.json')):
        return target
    with open(description_path, encoding='utf-8') as source:
        description = json.load(source)
    wanted = [asset for asset in description['assets']
              if asset['role'] in ('vendor.img', 'vendor-emmc.img') and not asset.get('packed')]
    places = {asset['role']: driverplaces.find_places(os.path.join(folder, asset['file'])) for asset in wanted}
    if not any(places.values()):
        return folder
    notice()
    files, _fetched = gpudriver.fetch(cache, say)
    driver = {entry[5]: data for entry, data in files}
    root = os.path.join(cache, 'with-driver')
    shutil.rmtree(root, ignore_errors=True)         # an earlier release's copies: made here, and made again when needed
    part = target + '.part'
    os.makedirs(part, mode=0o700)
    try:
        if shutil.disk_usage(part).free < 5 << 30:
            raise Refusal('space-here', 'This computer needs about 5 GB of free space.')
        for name in sorted(os.listdir(folder)):
            if name != 'release.json' and name not in [asset['file'] for asset in wanted]:
                _place(os.path.join(folder, name), os.path.join(part, name))
        for asset in wanted:
            new = os.path.join(part, asset['file'])
            shutil.copyfile(os.path.join(folder, asset['file']), new)
            if _sha256(new) != asset['sha256']:
                raise Refusal('release', 'The file %s is damaged. Download the zip again.' % asset['file'])
            if places[asset['role']]:
                driverplaces.fill(new, places[asset['role']], driver)
                asset['sha256'] = _sha256(new)
        with open(os.path.join(part, 'release.json'), 'w', encoding='utf-8') as new:
            json.dump(description, new, indent=2, sort_keys=True)
            new.write('\n')
        os.rename(part, target)
    except OSError as problem:
        raise Refusal('space-here', 'The release could not be prepared on this computer: %s' % problem)
    finally:
        shutil.rmtree(part, ignore_errors=True)
    return target
