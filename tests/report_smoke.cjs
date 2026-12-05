// Run with Playwright installed, or set PLAYWRIGHT_MODULE to its local path.
const {chromium}=require(process.env.PLAYWRIGHT_MODULE||'playwright');
const assert=require('node:assert/strict');
const {pathToFileURL}=require('node:url');
const path=require('node:path');
const [report,screenshot]=process.argv.slice(2);
(async()=>{
 const browser=await chromium.launch({headless:true,executablePath:process.env.CHROMIUM,
   args:['--no-sandbox','--no-zygote','--single-process'],
   timeout:8000});
 try{
   console.log('Chromium '+browser.version());
   const page=await browser.newPage();
   const errors=[];
   page.on('pageerror',e=>errors.push(String(e)));
   for(const width of [1280,390]){
     await page.setViewportSize({width,height:1050});
     await page.goto(pathToFileURL(path.resolve(report)).href);
     assert.equal(await page.locator('#points tr').count(),5);
     assert.equal(await page.locator('#chart polyline').count(),4);
     assert.ok(await page.locator('#scatter circle').count()>100);
     assert.equal(await page.locator('#cfo-chart polyline').count(),2);
     assert.match(await page.locator('#cfo-rows tr').nth(1).textContent(),/60\/60/);
     await page.selectOption('#cfo-offset','5.4');
     assert.match(await page.locator('#cfo-rows tr').nth(1).textContent(),/0\/60/);
     await page.selectOption('#cfo-offset','4.8');
     assert.equal(await page.locator('#clock-chart polyline').count(),2);
     const clockBefore=await page.locator('#clock-rows').textContent();
     await page.selectOption('#clock-offset','0');
     assert.notEqual(await page.locator('#clock-rows').textContent(),clockBefore);
     await page.selectOption('#clock-offset','100');
     assert.equal(await page.locator('#diag-rows tr').count(),4);
     assert.match(await page.locator('#diag-rows tr').nth(1).textContent(),/1\/40/);
     assert.match(await page.locator('#diag-rows tr').nth(2).textContent(),/40\/40/);
     await page.selectOption('#diag-case','holdout:14:100');
     assert.equal(await page.locator('#diag-bars .kpi').count(),2);
     await page.selectOption('#diag-case','original:14:100');
     assert.equal(await page.locator('#retry-rows tr').count(),3);
     assert.match(await page.locator('#retry-rows tr').nth(2).textContent(),/40\/40/);
     assert.equal(await page.locator('#soak-rows tr').count(),3);
     await page.selectOption('#retry-case','holdout:14:100');
     assert.equal(await page.locator('#retry-bars .kpi').count(),3);
     await page.selectOption('#retry-case','original:14:100');
     if(width===1280&&screenshot)await page.screenshot({path:screenshot,fullPage:true});
     const before=await page.locator('#main-code').textContent();
     await page.selectOption('#snr','2');
     assert.equal(await page.locator('#snr-value').textContent(),'2 dB');
     assert.notEqual(await page.locator('#main-code').textContent(),before);
     await page.locator('#legend button').first().click();
     assert.equal(await page.locator('#chart polyline').count(),3);
     assert.ok(await page.evaluate(()=>document.body.scrollWidth<=window.innerWidth));
     assert.deepEqual(errors,[]);
     console.log('PASS real Chromium '+width+'px: render, select, toggle, no page overflow');
   }
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
