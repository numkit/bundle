(function() {
    var earlyQueue = [];
    var realHandler = null;
    var drainScheduled = false;

    function drainQueue() {
        drainScheduled = false;
        while (typeof realHandler === 'function' && earlyQueue.length > 0) {
            var ev = earlyQueue.shift();
            realHandler(ev);
        }
    }

    Object.defineProperty(self, 'onmessage', {
        configurable: true,
        enumerable: true,
        get: function() { return realHandler; },
        set: function(fn) {
            realHandler = fn;
            if (typeof fn === 'function' && earlyQueue.length > 0 && !drainScheduled) {
                drainScheduled = true;
                setTimeout(drainQueue, 0);
            }
        }
    });

    self.addEventListener('message', function(ev) {
        if (ev && ev.data === 'setimmediate') {
            return;
        }
        if (typeof realHandler === 'function' && earlyQueue.length === 0 && !drainScheduled) {
            realHandler(ev);
        } else {
            earlyQueue.push(ev);
            if (typeof realHandler === 'function' && !drainScheduled) {
                drainScheduled = true;
                setTimeout(drainQueue, 0);
            }
        }
    });

    if (typeof Module !== 'undefined') {
        Module['preRun'] = Module['preRun'] || [];
        Module['preRun'].push(function() {
            if (typeof ENV !== 'undefined') {
                ENV['HOME'] = '/home/user';
            }
        });
    }
})();
