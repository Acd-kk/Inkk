// Minimal synchronous environment for the two bundled, offline libraries.
var window = this, globalThis = this
var console = {warn:function(){}, log:function(){}, error:function(){}, info:function(){}}
var performance = {now:function(){return Date.now()}}
function setTimeout(callback) { callback() }
function clearTimeout() {}
function atob(input) {
  var keys = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'
  var out = '', bits = 0, value = 0
  for (var i = 0; i < input.length; i++) {
    var n = keys.indexOf(input[i])
    if (n < 0) continue
    value = (value << 6) | n
    bits += 6
    if (bits >= 8) {
      bits -= 8
      out += String.fromCharCode((value >> bits) & 255)
    }
  }
  return out
}
if (!Object.fromEntries) Object.fromEntries = function(entries) {
  var out = {}
  for (var item of entries) out[item[0]] = item[1]
  return out
}
if (!Array.prototype.flat) Array.prototype.flat = function() {
  return this.reduce(function(acc, cur) { return acc.concat(cur) }, [])
}
if (!Array.prototype.flatMap) Array.prototype.flatMap = function(fn) { return this.map(fn).flat() }
if (!String.prototype.replaceAll) String.prototype.replaceAll = function(search, next) {
  return typeof search === 'string' ? this.split(search).join(next) : this.replace(search, next)
}
