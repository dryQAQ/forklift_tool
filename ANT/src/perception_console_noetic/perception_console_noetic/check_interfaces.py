#!/usr/bin/env python3
import json,subprocess,sys
from pathlib import Path
import argparse
import shutil

parser = argparse.ArgumentParser(description='比较本地与容器内 ROS 消息和服务的 MD5')
parser.add_argument('--container', required=True, help='运行中的容器名称或 ID')
parser.add_argument('--remote-setup', required=True, help='容器内工作空间 setup.bash 的绝对路径')
args = parser.parse_args()
if not args.container or args.container.startswith('-'):
    parser.error('--container 必须是有效的容器名称或 ID')
if not args.remote_setup.startswith('/'):
    parser.error('--remote-setup 必须为容器内的绝对路径')
if shutil.which('docker') is None:
    sys.exit('找不到必要命令：docker')
try:
    import rospkg,genmsg,genmsg.gentools,genmsg.msg_loader
except ImportError as exc:
    sys.exit('无法加载 ROS Python 模块，请先加载 ROS 和本地工作空间环境：' + str(exc))
rp=rospkg.RosPack()
# Warehouse messages use category subdirectories. Include each message parent.
# Warehouse 消息按分类放在子目录，加载依赖时必须包含真实文件父目录。
paths={}
for p in rp.list():
 root_messages=Path(rp.get_path(p))/'msg'
 paths[p]=sorted({str(root_messages)} | {str(f.parent) for f in root_messages.rglob('*.msg')})
ctx=genmsg.MsgContext.create_default()
root=Path(__file__).resolve().parent/'src'
names=[]
for pkg in root.iterdir():
 for kind in ('msg','srv'):
  names.extend((kind,pkg.name+'/'+p.stem) for p in (pkg/kind).glob('*.'+kind))
# Include transitive standard/JSK message dependencies in the comparison.
result={}
for kind,name in names:
 spec=(genmsg.msg_loader.load_msg_by_type(ctx,name,paths) if kind=='msg' else genmsg.msg_loader.load_srv_from_file(ctx,str(root/name.split('/')[0]/'srv'/(name.split('/')[1]+'.srv')),name))
 genmsg.msg_loader.load_depends(ctx,spec,paths)
 result[kind+':'+name]=genmsg.gentools.compute_md5(ctx,spec)
service_parts={n+suffix for kind,n in names if kind=='srv' for suffix in ('Request','Response')}
for name,spec in [(p+'/'+n,s) for p,items in ctx._registered_packages.items() if p for n,s in items.items()]:
 if name in service_parts: continue
 result['msg:'+name]=genmsg.gentools.compute_md5(ctx,spec)
remote_code='''import json,sys,rospkg,genmsg,genmsg.msg_loader,genmsg.gentools,os
rp=rospkg.RosPack(); paths={}; ctx=genmsg.MsgContext.create_default(); out={}
for p in rp.list():
 root=os.path.join(rp.get_path(p),'msg')
 paths[p]=[root]+[directory for directory,_,files in os.walk(root) if directory!=root and any(f.endswith('.msg') for f in files)]
for key in json.load(sys.stdin):
 kind,name=key.split(':',1)
 if kind=='msg': spec=genmsg.msg_loader.load_msg_by_type(ctx,name,paths)
 else: spec=genmsg.msg_loader.load_srv_from_file(ctx,os.path.join(rp.get_path(name.split('/')[0]),'srv',name.split('/')[1]+'.srv'),name)
 genmsg.msg_loader.load_depends(ctx,spec,paths);out[key]=genmsg.gentools.compute_md5(ctx,spec)
print(json.dumps(out))
'''
# Positional shell arguments preserve spaces and literal shell characters in paths.
remote_shell = """set -e
[[ -r "$1" ]] || { echo "容器内环境脚本不存在或不可读：$1" >&2; exit 1; }
source "$1"
if command -v python >/dev/null 2>&1; then
  exec python -c "$2"
elif command -v python3 >/dev/null 2>&1; then
  exec python3 -c "$2"
else
  echo '容器内找不到 Python 解释器' >&2
  exit 1
fi
"""
cmd=['docker','exec','-i',args.container,'bash','--noprofile','--norc','-c',remote_shell,
     'console-interface-check',args.remote_setup,remote_code]
p=subprocess.run(cmd,input=json.dumps(list(result)),text=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
if p.returncode:sys.exit(p.stderr)
remote=json.loads(p.stdout)
bad={k:[v,remote.get(k)] for k,v in result.items() if remote.get(k)!=v}
report={'checked':len(result),'mismatches':bad,'SafetyFeedback':result.get('msg:forklift_3d_protection/SafetyFeedback')}
print(json.dumps(report,indent=2));sys.exit(bool(bad))
