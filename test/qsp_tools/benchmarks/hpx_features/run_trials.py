#!/usr/bin/env python3
"""Supplementary exponential-block experiment; root runs under validation lock."""
from pathlib import Path
import argparse, cmath, hashlib, json, math, os, random, shlex, shutil, statistics, struct, subprocess, sys, time
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--setup-only',action='store_true',
    help='build, characterize and prepare inputs, then exit before timing/profile/RSS runs')
parser.add_argument('--jobs', type=int, default=1,
    help='positive compile-job count, including generator/native attestation rebuilds (default: 1)')
options=parser.parse_args()
if options.jobs < 1: parser.error('--jobs must be positive')
source=Path.cwd().resolve()
sha=subprocess.check_output(['git','rev-parse','HEAD'],text=True).strip()
root=source/'out/ewh17-trials'/sha[:12]
root.mkdir(parents=True,exist_ok=True)
build=source/'out/build'/('system-release-ewh17-trials-'+sha[:12])
binary=build/'test/qsp_tools/benchmarks/hpx_features/hpx_feature_trial_bench'

def digest(path):return hashlib.sha256(Path(path).read_bytes()).hexdigest()
def write(name,value):
    path=root/name;path.write_text(json.dumps(value,sort_keys=True,indent=2)+'\n');return path

receipt={'commit':sha,'driver_sha256':digest(__file__),'commands':[],
    'TMPDIR':os.environ['TMPDIR'],'compile_jobs':options.jobs,'diagnostics_during_timing':False,
    'orchestration_wall_scope':'receipt serialization, process launch, output collection and child execution',
    'measurement_scope':'supplementary independent Weiss exponential blocks; no completion/FFT/inverse/full-QSP timing'}
shutil.copyfile(__file__,root/'trial-driver.py')
def execute(argv,**kwargs):
    receipt['commands'].append(list(map(str,argv)));write('execution-receipt.json',receipt)
    completed=subprocess.run(list(map(str,argv)),check=False,**kwargs)
    if completed.returncode:
        write('failed-command.json',{'argv':list(map(str,argv)),'returncode':completed.returncode,
              'stdout':completed.stdout,'stderr':completed.stderr})
        raise subprocess.CalledProcessError(completed.returncode,argv,completed.stdout,completed.stderr)
    return completed

cmake=Path(shutil.which('cmake')).resolve()
configure=[str(cmake),'--preset','system-release','-B',str(build),
    '-DCMAKE_BUILD_TYPE=Release','-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS='+str(options.jobs),'-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG',
    '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON','-Dquest_qsvt_ENABLE_QUEST=OFF',
    '-DCMAKE_DISABLE_FIND_PACKAGE_QuEST=ON','-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON',
    '-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON','-Dquest_qsvt_ENABLE_CACHE=OFF',
    '-DCMAKE_CXX_COMPILER_LAUNCHER=','-DCMAKE_C_COMPILER_LAUNCHER=',
    '-Dquest_qsvt_ENABLE_IPO=OFF','-Dquest_qsvt_ENABLE_INSTALL=OFF',
    '-Dquest_qsvt_FFT_BACKEND=POCKETFFT']
execute(configure)
execute([str(cmake),'--build',str(build),'--parallel',str(options.jobs),'--target',
         'hpx_feature_trial_tests','hpx_feature_trial_bench'])
execute([str(binary.parent/'hpx_feature_trial_tests'),'[hpx-feature]','--reporter','compact'])
shutil.copyfile(build/'compile_commands.json',root/'compile_commands.json')
shutil.copyfile(build/'CMakeCache.txt',root/'CMakeCache.txt')
with (root/'ninja-commands.txt').open('w') as out:
    execute([shutil.which('ninja'),'-C',str(build),'-t','commands','hpx_feature_trial_bench'],stdout=out)
with (root/'effective-compiler-arguments.txt').open('w') as out:
    for entry in json.loads((build/'compile_commands.json').read_text()):
        if entry['file'].endswith(('hpx_features/trial.cpp','hpx_features/trial_benchmark.cpp','intervals.cpp')):
            argv=shlex.split(entry['command'])
            execute([argv[0],'-###',*argv[1:]],cwd=entry['directory'],stdout=out,stderr=out)
cpus=[];physical=set()
for cpu in sorted(os.sched_getaffinity(0)):
    topology=Path('/sys/devices/system/cpu')/f'cpu{cpu}'/'topology'
    key=((topology/'physical_package_id').read_text().strip(),(topology/'core_id').read_text().strip())
    if key not in physical:cpus.append(cpu);physical.add(key)
    if len(cpus)==4:break
if len(cpus)<4:raise RuntimeError('Four physical cores required')
write('machine.json',{'cpuinfo':Path('/proc/cpuinfo').read_text(),'cpus':cpus,
    'numa_nodes':{str(cpu):[p.name for p in (Path('/sys/devices/system/cpu')/f'cpu{cpu}').glob('node*')] for cpu in cpus},
    'kernel':os.uname().release,'binary_sha256':digest(binary),
    'compiler':os.environ.get('CXX'),'stdlib':'libstdc++',
    'allocator':'HPX configured and linked jemalloc; process malloc interposition unobserved',
    'fft_backend':'pocketfft configured, no FFT performed in this supplementary scope',
    'hpx':'2.0.0','stack_policy':'large','scheduler':'local-priority-fifo','pool':'default'})
taskset=Path(shutil.which('taskset')).resolve()
write('taskset-tool.json',{'path':str(taskset),'sha256':digest(taskset)})
time_binary=Path('/usr/bin/time').resolve()
write('time-tool.json',{'absolute_path':str(time_binary),'sha256':digest(time_binary),
    'version':subprocess.check_output([str(time_binary),'--version'],text=True)})
# Independent polynomial factor: b=.2(1+z^k), a=c(1-r*z^k).
# c^2=(.92+sqrt(.84))/2 and r=.04/c^2 give |a|^2+|b|^2=1.
y=(.92+math.sqrt(.84))/2;c=math.sqrt(y);r=.04/y
for grid in (8192,16384,65536):
    phases=[cmath.rect(1.,2*math.pi*(index%8)/8) for index in range(grid)]
    analytic=[math.log(c)+cmath.log(1-r*z) for z in phases]
    oracle=[c*(1-r*z) for z in phases]
    path=root/f'input-{grid}.bin'
    with path.open('wb') as out:
        for value in analytic+oracle:out.write(struct.pack('<dd',value.real,value.imag))
    write(f'input-{grid}.json',{'grid':grid,'degree':grid//8,'b_coefficients':{'0':.2,str(grid//8):.2},
        'c':c,'r':r,'binary_sha256':digest(path),'format':'little-endian f64 complex: analytic[N], oracle[N]',
        'oracle':'independent linear polynomial factor a=c(1-r*z^k); no exp evaluation in oracle'})

if options.setup_only:
    write('setup-completed.json',{'commit':sha,'binary_sha256':digest(binary),
        'measurements_executed':False})
    sys.exit(0)

# All compilation is finished. The root wrapper still holds its shared lock.
# Each child is a fresh process on the same selected physical cores. Profile
# runs are independent of fast timings; GNU Time control runs perform no solve.
runtime_env={'PATH':os.environ['PATH'],'LC_ALL':'C'}
rows=[]
order_rng=random.Random(17)
for workers in (1,2,4):
    affinity=','.join(map(str,cpus[:workers]))
    for grid in (8192,16384,65536):
        modes=list(range(5));order_rng.shuffle(modes)
        for mode in modes:
            base=[str(binary),str(mode),str(workers),str(grid),str(root/f'input-{grid}.bin')]
            key=f'{workers}-{grid}-{mode}'
            for operation in ('control','timing','profile'):
                command=[str(taskset),'-c',affinity,str(time_binary),'-v','-o',str(root/f'{key}-{operation}.time'),'--',*base,operation]
                start=time.monotonic_ns()
                result=execute(command,env=runtime_env,capture_output=True,text=True)
                elapsed=time.monotonic_ns()-start
                (root/f'{key}-{operation}.stdout').write_text(result.stdout)
                (root/f'{key}-{operation}.stderr').write_text(result.stderr)
                record=json.loads(result.stdout)
                record.update({'operation':operation,'affinity':affinity,'orchestration_wall_ns':elapsed,
                    'input_sha256':digest(root/f'input-{grid}.bin'),'binary_sha256':digest(binary)})
                if operation=='timing':
                    samples=record['samples_ns'];median=statistics.median(samples)
                    mad=statistics.median(abs(x-median) for x in samples)
                    record.update({'median_ns':median,'mad_ns':mad,'normalized_mad':mad/median})
                rows.append(record)
                write('results.json',rows)
timings={(r['workers'],r['grid'],r['mode']):r for r in rows if r['operation']=='timing'}
comparisons=[]
for (workers,grid,mode),row in timings.items():
    if mode=='individual':continue
    ref=timings[workers,grid,'individual']
    rng=random.Random(17)
    ratios=sorted(statistics.median(rng.choices(row['samples_ns'],k=5))/
                  statistics.median(rng.choices(ref['samples_ns'],k=5)) for _ in range(2000))
    comparisons.append({'workers':workers,'grid':grid,'mode':mode,
        'target_over_individual':row['median_ns']/ref['median_ns'],
        'bootstrap_95_percent_interval':[ratios[49],ratios[1949]],
        'uncertainty_scope':'independent sample median bootstrap, five warm observations/process; no cross-run or whole-pipeline claim'})
write('comparisons.json',comparisons)
write('completed.json',{'commit':sha,'rows':len(rows),'binary_sha256':digest(binary)})
