'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const env = {};
vm.runInNewContext(fs.readFileSync(__dirname + '/legacy.js','utf8'),env);
const steps = { s:['setup',2,'A'], n:['notice',2,'A'], r:['reply',3,'A'], t:['sent',3,'A'], p:['traffic',3,'A'], x:['close',2,'A'], y:['close',3,'A'], z:['close',12,'A'] };
function run(seq,change){
  const state = env.createLegacyState(2,'A');
  const ready = [];
  for (const item of seq) {
    const step = [...steps[item]];
    if(change) change(step);
    if (state.input(...step)) ready.push(item);
  }
  return ready.length;
}
let cases=0;
function check(seq,n,edit) {assert.equal(run(seq,edit),n,seq); cases++;}
for(const seq of ['snrtp','srtnp','srntp','ssnrttpp','sznrtp','srptnp','snrtrp','srrntrp']) check(seq,1);
for(const seq of ['','snrt','nrtp','srtp','sntp','snrp','snrtxp','snrtyp','xsnrtp','snrxtp','snyrt','sntpr','tsnrp','nstrp','snrtsp','snrtsrp','srtn','snrpt']) check(seq,0);
for(const event of Object.keys(steps).slice(0,5))check('snrtp',0,a=>{if(a[0]===steps[event][0])a[2]='B'});
for(const event of ['s','n','r','t','p'])check('snrtp',0,a=>{if(a[0]===steps[event][0])a[1]=9});
check('snrtp',0,a=>{if(a[1]===3)a[1]=2;});
check('snrtp',0,a=>{if(a[0]==='sent')a[1]=-1});
console.log(cases+' state-machine checks passed');

