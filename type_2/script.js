const span = document.querySelector('.val');
const parent = span.parentElement;

function updWdth() {
    const raw = getComputedStyle(parent).getPropertyValue('--wdth').trim();

    const num = parseFloat(raw);

    if (!isNaN(num)) {
        span.textContent = Math.round(num);
    }
    
    requestAnimationFrame(updWdth)
}

requestAnimationFrame(updWdth);
