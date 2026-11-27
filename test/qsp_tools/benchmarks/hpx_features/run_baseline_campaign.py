#!/usr/bin/env python3
"""Root-owned schema-0.4 NLFT baseline for .17; never run outside validation lock."""
from pathlib import Path
import argparse, hashlib, json, os, re, shlex, shutil, subprocess, sys
from datetime import datetime, timezone
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--setup-only', action='store_true',
    help='materialize and attest fresh builds, then exit before timing or RSS runs')
parser.add_argument('--jobs', type=int, default=1,
    help='positive compile-job count, including generator/native attestation rebuilds (default: 1)')
options = parser.parse_args()
if options.jobs < 1: parser.error('--jobs must be positive')
source = Path.cwd().resolve()
sys.path.insert(0, str(source / 'test/qsp_tools/benchmarks'))
import campaign_validation as contract
import input_generator_contract as gen
import materialize_input_generator_stamp as materialize_gen
import materialize_native_build_stamp as materialize_native
import run_nlft_openmp_campaign as runner

sha = subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip()
root = source / 'out/ewh17-campaign' / sha[:12]
root.mkdir(parents=True, exist_ok=True)
build_dir = source / 'out/build' / ('system-release-ewh17-campaign-' + sha[:12])
generator_root = Path(os.environ.get('QUEST_HPX_TRIAL_GENERATOR_BUILD_ROOT', str(source.parent / 'out/build')))
generator_dir = generator_root / ('system-release-ewh17-generator-' + sha[:12])
disk_tmp = Path(os.environ['TMPDIR']).resolve()
if not disk_tmp.is_dir(): raise RuntimeError('TMPDIR must name the caller-provided disk temporary directory')

def write(name, value):
    path = root / name
    path.write_text(json.dumps(value, sort_keys=True, indent=2) + '\n')
    return path

def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def tool(name):
    path = shutil.which(os.environ.get(name.upper(), name))
    if path is None: raise RuntimeError('Missing tool: ' + name)
    return Path(path).absolute()

cc, cxx = tool('cc'), tool('cxx') if os.environ.get('CXX') else tool('c++')
cmake, ninja = tool('cmake').resolve(), tool('ninja').resolve()
prefixes = list(dict.fromkeys(Path(x).resolve() for x in os.environ['CMAKE_PREFIX_PATH'].split(';') if x))
if len(prefixes) == 1 and ':' in str(prefixes[0]):
    prefixes = list(dict.fromkeys(Path(x).resolve() for x in os.environ['CMAKE_PREFIX_PATH'].split(':') if x))
hpx = next(p for p in prefixes if (p / 'lib/cmake/HPX/HPXConfig.cmake').is_file())
jemalloc = next(p for p in prefixes if (p / 'include/jemalloc/jemalloc.h').is_file())
toolchain_env = {k:v for k,v in os.environ.items() if k.startswith('NIX_')}
receipt = {'commit':sha, 'driver_sha256':digest(Path(__file__)),
           'started_utc':datetime.now(timezone.utc).isoformat(), 'resource_environment_override':{'TMPDIR':str(disk_tmp)},
           'compile_jobs':options.jobs, 'commands':[], 'scope':'baseline NLFT stages, not final release qualification'}

shutil.copyfile(__file__, root/'campaign-driver.py')

def execute(argv, environment=None, **kwargs):
    env = dict(environment if environment is not None else os.environ)
    env['TMPDIR'] = str(disk_tmp)
    receipt['commands'].append({'argv':list(map(str,argv)), 'TMPDIR':str(disk_tmp)})
    write('execution-receipt.json',receipt)
    subprocess.run(list(map(str,argv)), env=env, check=True, **kwargs)

# The strict generator stamp describes its closed semantic environment. The
# adjacent receipt records this sole resource-only override of actual children.
generator_stamp_path = root / 'generator-stamp.json'
if generator_stamp_path.exists():
    generator_stamp = gen.load_and_validate_build_stamp(generator_stamp_path,
        expected_sha256=digest(generator_stamp_path), expected_commit=sha)
else:
    generator_stamp, _ = materialize_gen.materialize(
        source=source, build=generator_dir, stamp_path=generator_stamp_path,
        cxx=cxx, cc=cc, cmake=cmake, ninja=ninja,
        dependency_prefixes=prefixes, toolchain_environment=toolchain_env,
        hpx_dir=hpx/'lib/cmake/HPX', dependency_manifests=[source/'flake.lock',source/'devenv.lock'],
        overwrite=False,jobs=options.jobs,command_runner=lambda command,environment: execute(command,environment))

identity = gen.generator_identity(generator_stamp, stamp_sha256=digest(generator_stamp_path))
bundle = {key:generator_stamp['build_inputs']['dependencies'][key]
          for key in ('dependency_prefixes','dependency_provenance','dependency_set_sha256')}
compiler_banner = subprocess.check_output([str(cxx),'--version'],text=True).splitlines()[0]
compiler_version = re.search(r'\)\s+(\d+\.\d+(?:\.\d+)?)',compiler_banner).group(1)
compiler = {'id':'GNU','version':compiler_version,
            'target':subprocess.check_output([str(cxx),'-dumpmachine'],text=True).strip(),
            'c_executable':str(cc),'cxx_executable':str(cxx)}
hpx_lib = (hpx/'lib/libhpx.so').resolve()
allocator_lib = (jemalloc/'lib/libjemalloc.so').resolve()
allocator_version = re.search(r'#define JEMALLOC_VERSION\s+"([^"]+)"',
                             (jemalloc/'include/jemalloc/jemalloc.h').read_text()).group(1)
allocator = {'schema_version':'nlft-allocator-1','kind':'jemalloc','provider':'jemalloc',
    'version':allocator_version,'library':{'absolute_path':str(allocator_lib),'sha256':digest(allocator_lib)},
    'configuration':{'hpx_malloc':'jemalloc','evidence_scope':'build-configuration-and-link-inputs',
                     'process_malloc_binding':'unobserved'}}
measurement = {'instrumentation_kind':'none','allocator':allocator,
               'allocator_identity_sha256':contract.canonical_sha256(allocator)}
write('measurement-contract.json',measurement)
capabilities = {'scope_contract_ids':['completion_inverse'],'executor_kinds':['sequenced','hpx'],
    'fft_backends':['pocketfft'],'evidence':{
        'correctness':[x for x in contract.CORRECTNESS_FIELDS if x != 'solver_response_linf'],
        'resource_policy':list(contract.RESOURCE_POLICY_FIELDS),
        'task_policy':['coefficient_cutoff','weiss_pointwise_cutoff','weiss_residual_pair_cutoff']}}
implementation = {'id':'ewh17-baseline','label':'shared kernels and publication NLFT baseline',
    'git_commit':sha,'git_dirty':False,'project_generation':'0.4','api_generation':'0.4','capabilities':capabilities}
build = {'id':'ewh17-native','implementation_id':implementation['id'],'fft_backend':'pocketfft',
    'task_runtime':'hpx','cplusplus':202302,'binary_sha256':'0'*64,'build_stamp_sha256':'0'*64,
    'instrumentation_kind':'none','instrumentation_identity_sha256':hashlib.sha256(b'').hexdigest(),
    'allocator_identity_sha256':measurement['allocator_identity_sha256'],
    'provenance':{'host':runner.inspect_live_host(),'compiler':compiler,
        'build':{'build_type':'Release','configure_release_flags':['-O3','-DNDEBUG'],
            'release_flags':['-O3','-DNDEBUG'],'interprocedural_optimization':False,
            'shared_libraries':False,'compiler_cache':'none','cmake_generator':'Ninja',
            **bundle,'toolchain_provenance':generator_stamp['build_inputs']['toolchain']['toolchain_provenance']},
        'runtime':{'kind':'hpx','name':'HPX','version':'2.0.0',
                   'absolute_path':str(hpx_lib),'sha256':digest(hpx_lib)}}}
cpus=[]; physical=set()
for cpu in sorted(os.sched_getaffinity(0)):
    topology=Path('/sys/devices/system/cpu')/f'cpu{cpu}'/'topology'
    pair=((topology/'physical_package_id').read_text().strip(),(topology/'core_id').read_text().strip())
    if pair not in physical: cpus.append(cpu);physical.add(pair)
    if len(cpus)==4:break
if len(cpus)<4: raise RuntimeError('Four allowed physical cores required')
runs=[]
for workers in (0,2,4):
    ex={'kind':'hpx' if workers else 'sequenced','hpx_version':'2.0.0' if workers else None,
        'requested_workers':workers or None,'effective_workers':workers or 1,
        'scheduler':'local-priority-fifo' if workers else None,'pool':'default' if workers else None}
    runs.append({'id':f'hpx-{workers}' if workers else 'sequenced','build_id':build['id'],
        'executor':ex,'affinity':runner._canonical_cpu_affinity(set(cpus[:workers or 1])),
        'record_kinds':['timing','rss'],'environment':contract.canonical_run_environment(ex)})
cases=[];raw_cases=[]
for degree in (16,512,2048):
    case={'case_id':f'two-term-{degree}','family':'filter','source_basis':'Monomial',
          'degree':degree,'solver_route':'phases'}
    cases.append(case)
    coeff=[0.0]*(degree+1);coeff[0]=coeff[-1]=0.2
    raw_cases.append({k:v for k,v in case.items() if k!='solver_route'} | {
        'sup_norm_estimate':0.4,'canonical_minimum_order':0,
        'canonical_coefficients_real':coeff,'canonical_coefficients_imag':[0.0]*(degree+1)})
corpus=write('corpus.json',{'schema_version':'0.1.0','campaign_profile':'hpx-feature-baseline',
    'seed':17,'generation_timestamp_utc':datetime.now(timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ'),
    'cases':raw_cases})
time_tool=Path('/usr/bin/time').resolve()
time_banner=subprocess.check_output([str(time_tool),'--version'])
measure_tool={'id':'gnu-time','adapter_kind':'gnu-time-v1','absolute_path':str(time_tool),
    'resolved_path':str(time_tool),'version':time_banner.decode().splitlines()[0],
    'version_output_sha256':hashlib.sha256(time_banner).hexdigest(),'binary_sha256':digest(time_tool),
    'native_unit':'KiB','invocation':['-v','-o','{report}','--']}
manifest={'schema_version':contract.SCHEMA_VERSION,'campaign_id':'ewh17-nlft-baseline-'+sha[:12],
    'input_generator':identity,'corpus':{'path':corpus.name,'sha256':digest(corpus),'bytes':corpus.stat().st_size,
        'schema_version':'0.1.0','profile':'hpx-feature-baseline','seed':17,
        'ordered_case_ids_sha256':contract.canonical_sha256([x['case_id'] for x in cases])},
    'mode':'canonical','warmup_count':1,'sample_count':5,'implementations':[implementation],
    'builds':[build],'runs':runs,'scope_contracts':[{'id':s,**contract.SCOPE_CONTRACTS[s]} for s in contract.SCOPES],
    'comparisons':[{'id':'scaling-'+r['id'],'reference_run_id':'sequenced','target_run_id':r['id'],
        'scope_contract_ids':['completion_inverse'],'comparison_class':'certified_common_admission',
        'semantic_equivalence_class':'weiss-nlft-stage-baseline-0.4','require_timed_input_identity':False,
        'require_common_resource_admission':True} for r in runs[1:]],
    'artifacts':[],'measurement_tools':[measure_tool],'profile_plans':[],'cases':cases,'expected_invalid':{},
    'rss_plans':[{'id':r['id']+'-'+c['case_id'],'run_id':r['id'],'case_id':c['case_id'],
        'scope_contract_id':'completion_inverse','pair_count':2,'measurement_tool_id':'gnu-time',
        'launch_order':contract.RSS_LAUNCH_ORDER,'control_contract':{'schema_version':contract.RSS_CONTROL_SCHEMA,
        'input_admission':True,'runtime_initialization':True,'execution_count':0,'validation_count':0}}
        for r in runs for c in cases]}
manifest_path=write('manifest.json',manifest)
contract._validate_manifest(manifest,manifest_path)
identity_hash=runner.build_identity_sha256(manifest,implementation,build)
configure=[str(cmake),'--preset','system-release','-S',str(source),'-B',str(build_dir),
    '-DCMAKE_BUILD_TYPE=Release','-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS='+str(options.jobs),
    '-DCMAKE_PREFIX_PATH='+';'.join(map(str,prefixes)), '-DCMAKE_MAKE_PROGRAM='+str(ninja),
    '-DCMAKE_CXX_COMPILER='+str(cxx),'-DCMAKE_C_COMPILER='+str(cc),
    '-DCMAKE_CXX_COMPILER_LAUNCHER=','-DCMAKE_C_COMPILER_LAUNCHER=',
    '-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG','-DCMAKE_EXPORT_COMPILE_COMMANDS=ON',
    '-Dquest_qsvt_ENABLE_CACHE=OFF','-Dquest_qsvt_ENABLE_IPO=OFF','-Dquest_qsvt_ENABLE_INSTALL=OFF',
    '-Dquest_qsvt_ENABLE_QUEST=OFF','-DCMAKE_DISABLE_FIND_PACKAGE_QuEST=ON',
    '-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON','-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON',
    '-Dquest_qsvt_FFT_BACKEND=POCKETFFT','-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256='+identity_hash,
    '-DQUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256='+measurement['allocator_identity_sha256']]
write('configure-command.json',configure)
base_env=gen.generator_environment(generator_stamp['build_inputs'])
# Native attestation rejects ambient loader controls. The generator's closed
# build environment remains specific to generator/build execution, while native
# attestation receives only PATH and the already recorded wrapper controls.
clean_env={'PATH':base_env['PATH'],**toolchain_env}
execute(configure,base_env)
execute([str(cmake),'--build',str(build_dir),'--parallel',str(options.jobs),'--target','nlft_bench_harness'],base_env)
# Capture selected effective driver arguments, including Nix wrapper hardening.
# -### prints the real commands without running the frontend or assembler.
commands=json.loads((build_dir/'compile_commands.json').read_text())
with (root/'effective-compiler-arguments.txt').open('w') as effective:
    for entry in commands:
        if entry['file'].endswith(('nlft_bench_harness.cpp','intervals.cpp','numeric_bounds.cpp')):
            argv=shlex.split(entry['command'])
            execute([argv[0],'-###',*argv[1:]],base_env,cwd=entry['directory'],
                    stdout=effective,stderr=effective)
binary=build_dir/'test/qsp_tools/nlft_bench_harness'
stamp_path=root/'native-stamp.json'
stamp_result=materialize_native.materialize(manifest=manifest,build_id=build['id'],source=source,
    build_directory=build_dir,binary=binary,cmake=cmake,ninja=ninja,configure_command=configure,
    output=stamp_path,measurement_contract=measurement,overwrite=True,jobs=options.jobs,
    inherited_environment=clean_env,
    subprocess_runner=lambda command,environment:execute(command,environment))
build['binary_sha256']=stamp_result['binary_sha256']
build['build_stamp_sha256']=stamp_result['build_stamp_sha256']
write('manifest.json',manifest)
args=['--manifest',str(manifest_path),'--harness',f'{build["id"]}={binary}']
# Each runner executes in the declared clean compiler environment and re-attests
# all files. Parent validation lock remains held through both timing and RSS.
for operation in ('validate','dry-run','rss-dry-run'):
    selected=['--manifest',str(manifest_path)] if operation=='validate' else args
    with (root/(operation+'.json')).open('w') as out:
        execute([sys.executable,str(source/'test/qsp_tools/benchmarks/run_nlft_hpx_campaign.py'),operation,*selected],
                clean_env,stdout=out)
if options.setup_only:
    write('setup-completed.json',{'commit':sha,'manifest_sha256':digest(manifest_path),
        'native_stamp_sha256':digest(stamp_path),'measurements_executed':False})
    sys.exit(0)
shared=args+['--build-stamp',f'{build["id"]}={stamp_path}',
    '--input-generator',generator_stamp['executable']['absolute_path'],
    '--input-generator-stamp',str(generator_stamp_path)]
for operation,output in (('run','timings.jsonl'),('rss-run','rss')):
    if operation == 'rss-run':
        (root/output).mkdir(exist_ok=True)
    execute([sys.executable,str(source/'test/qsp_tools/benchmarks/run_nlft_hpx_campaign.py'),operation,
             *shared,'--output',str(root/output)],clean_env)
execute([sys.executable,str(source/'test/qsp_tools/benchmarks/analyze_nlft_hpx_campaign.py'),
         '--manifest',str(manifest_path),'--input',str(root/'timings.jsonl'),
         '--output-dir',str(root/'analysis')],clean_env)
with (root/'rss-analysis.json').open('w') as out:
    execute([sys.executable,str(source/'test/qsp_tools/benchmarks/analyze_nlft_rss.py'),
             str(manifest_path),str(root/'rss')],clean_env,stdout=out)
write('completed.json',{'commit':sha,'manifest_sha256':digest(manifest_path)})
