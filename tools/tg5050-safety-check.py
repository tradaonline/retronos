from pathlib import Path
import subprocess as sp
import tempfile
import sys


def fan(w):
    source = Path('tools/tg5050-fand.c').read_text()
    block = source.split('/* 3. PWM fan curve every 3s */', 1)[1].split('/* 3. Auto-idle', 1)[0]
    block = block.replace('/sys/class/thermal/', str(w) + '/')
    code = source[:source.index('#define FAN_PWM')] + '#include <assert.h>\n'
    code += f'#define FAN_PWM "{w}/pwm"\n#define FAN_MODE_FILE "{w}/mode"\n'
    code += source[source.index('static bool read_line'):source.index('static void set_cpu_profile')]
    code += '''
static void run(int expected) {
    int tick = 0, cur_eff = 1, cur_pwm = -1;
    write_file_create(FAN_PWM, "");
''' + block + '''
    assert(read_ll(FAN_PWM, -1) == expected);
}
int main(void) {
    run(255);
    return 0;
}
'''
    code = code.replace('    run(255);', '\n'.join(
        f'    write_file_create("{w}/thermal_zone0/temp", "{value}");\n    run({expected});'
        for value, expected in [('invalid', 255), ('45000junk', 255), ('999999999999999999999999', 255), ('45000', 0), ('73000', 255)]
    ) + '\n    unlink("' + str(w) + '/thermal_zone0/temp");\n    run(255);')
    (w/'thermal_zone0').mkdir()
    (w/'pwm').write_text('255\n')
    (w/'test.c').write_text(code)
    sp.run(['cc', '-Itools', str(w/'test.c'), '-o', str(w/'fan')], check=True)
    sp.run(['./fan'], cwd=w, check=True)


def ota(w):
    src = Path('plastron/buildroot/board/tg5050/p4-init').read_text()
    fn = src[src.index('flash_part() {'):src.index('# Locate removable SD')]
    (w/'bb').write_text('''#!/bin/sh
if [ "$1" = dd ] && [ "${CORRUPT:-0}" = 1 ]; then
    case "$3" in
        of=slot) dd "$2" "$3" bs=1M conv=fsync || exit; printf X | dd of=slot bs=1 seek=4 conv=notrunc 2>/dev/null; exit $? ;;
    esac
fi
exec "$@"
''')
    (w/'bb').chmod(0o700)
    sp.run(['sh', '-ec', 'BB=./bb\n' + fn + '''
printf hsqsnew > valid
sum=$(sha256sum valid); sum=${sum%% *}
cp valid staged
printf hsqsold > slot
if CORRUPT=1 flash_part staged slot hsqs 4 512 "$sum" 7; then
    echo 'Corrupt readback accepted' >&2; exit 1
fi
test -f staged
printf hsqsbad > staged
printf hsqsold > slot
if flash_part staged slot hsqs 4 512 "$sum" 7; then
    echo 'Bad staged hash accepted' >&2; exit 1
fi
test "$(cat slot)" = hsqsold
cp valid staged
flash_part staged slot hsqs 4 512 "$sum" 7
cmp valid slot
test ! -e staged
'''], cwd=w, check=True)


with tempfile.TemporaryDirectory() as tmp:
    globals()[sys.argv[1]](Path(tmp))
print(f'tg5050 {sys.argv[1]}: OK')
