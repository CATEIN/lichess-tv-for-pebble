#
# This file is the default set of rules to compile a Pebble application.
#
# Feel free to customize this to your needs.
#
import glob
import os
import os.path
import zipfile

top = '.'
out = 'build'


def options(ctx):
    ctx.load('pebble_sdk')


def configure(ctx):
    """
    This method is used to configure your build. ctx.load(`pebble_sdk`) automatically configures
    a build for each valid platform in `targetPlatforms`. Platform-specific configuration: add your
    change after calling ctx.load('pebble_sdk') and make sure to set the correct environment first.
    Universal configuration: add your change prior to calling ctx.load('pebble_sdk').
    """
    ctx.load('pebble_sdk')


def build(ctx):
    ctx.load('pebble_sdk')

    build_worker = os.path.exists('worker_src')
    binaries = []

    cached_env = ctx.env
    for platform in ctx.env.TARGET_PLATFORMS:
        ctx.env = ctx.all_envs[platform]
        ctx.set_group(ctx.env.PLATFORM_NAME)
        app_elf = '{}/pebble-app.elf'.format(ctx.env.BUILD_DIR)
        ctx.pbl_build(source=ctx.path.ant_glob('src/c/**/*.c'), target=app_elf, bin_type='app')

        if build_worker:
            worker_elf = '{}/pebble-worker.elf'.format(ctx.env.BUILD_DIR)
            binaries.append({'platform': platform, 'app_elf': app_elf, 'worker_elf': worker_elf})
            ctx.pbl_build(source=ctx.path.ant_glob('worker_src/c/**/*.c'),
                          target=worker_elf,
                          bin_type='worker')
        else:
            binaries.append({'platform': platform, 'app_elf': app_elf})
    ctx.env = cached_env

    ctx.set_group('bundle')
    ctx.pbl_bundle(binaries=binaries,
                   js=ctx.path.ant_glob(['src/pkjs/**/*.js',
                                         'src/pkjs/**/*.json',
                                         'src/common/**/*.js']),
                   js_entry_file='src/pkjs/index.js')

    ctx.add_post_fun(strip_js_source_map)


def strip_js_source_map(ctx):
    """Drops pebble-js-app.js.map from the built .pbw.

    The SDK always bundles webpack's source map, and with the on-phone
    Stockfish engine embedded in the JS (src/pkjs/stockfish_engine.js) that
    map is a second ~2.6MB copy of it - enough to push the .pbw past the
    app store's upload limit ("Request Entity Too Large"). Nothing on the
    phone or watch needs it; without it, phone log line numbers point into
    the bundled pebble-js-app.js instead of the original source files.
    Entries are copied as-is (the SDK stores them uncompressed).
    """
    for pbw in glob.glob(os.path.join(ctx.out_dir, '*.pbw')):
        with zipfile.ZipFile(pbw) as src:
            if 'pebble-js-app.js.map' not in src.namelist():
                continue
            tmp = pbw + '.tmp'
            with zipfile.ZipFile(tmp, 'w') as dst:
                for info in src.infolist():
                    if info.filename != 'pebble-js-app.js.map':
                        dst.writestr(info, src.read(info.filename))
        os.replace(tmp, pbw)
