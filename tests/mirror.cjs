// Node is needed only for this optional browser/CLI differential test.
const fs=require('node:fs'),vm=require('node:vm'),cp=require('node:child_process');
const code=fs.readFileSync('doc/三方合并实验室.html','utf8').split('<script>')[1].split('// End of pure merge functions.')[0];
const {plan,output}=vm.runInNewContext(code+'\n;({plan,output})');
const rows=cp.execFileSync('./test_mirror',{encoding:'utf8',maxBuffer:16*1024*1024}).trimEnd().split('\n');
for(const [i,row] of rows.entries()){
 const [a,b,c,expected,count]=row.split('\t').map(s=>s.replaceAll('\\n','\n'));
 const {chunks}=plan(a,b,c);
 if(output(chunks)!==expected||chunks.filter(c=>c.kind==='over').length!==Number(count))
  throw Error('Mismatch '+i+' '+JSON.stringify({a,b,c,expected,actual:output(chunks)}));
}
console.log('Browser / C++ agreement: '+rows.length+' triples');
