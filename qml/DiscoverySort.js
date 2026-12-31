.pragma library

var defaultMode = "nameAsc"
var options = [
    { value: defaultMode, label: "名称升序" },
    { value: "nameDesc", label: "名称降序" },
    { value: "latest", label: "最新在上" }
]

function compareNameParts(left, right) {
    var count = Math.min(left.length, right.length)
    for (var i = 0; i < count; ++i) {
        var a = left[i], b = right[i]
        if (a === b) continue
        if (i % 2 === 0) {
            var order = a.localeCompare(b)
            if (order) return order
        } else {
            // Compare digit runs without losing precision on long numbers.
            var digitsA = a.replace(/^0+/, ""), digitsB = b.replace(/^0+/, "")
            if (digitsA.length !== digitsB.length) return digitsA.length - digitsB.length
            if (digitsA !== digitsB) return digitsA < digitsB ? -1 : 1
            return a.length - b.length
        }
    }
    return left.length - right.length
}

function sorted(listed, mode) {
    var keyed = listed.map(function(entry, index) {
        var parts = (entry.name || entry.id).toLowerCase().split(/([0-9]+)/)
        return { entry: entry, parts: parts, date: entry.date || "", index: index }
    })
    var direction = mode === "nameDesc" ? -1 : 1
    keyed.sort(function(a, b) {
        if (mode === "latest" && a.date !== b.date) return a.date > b.date ? -1 : 1
        return direction * compareNameParts(a.parts, b.parts) || a.index - b.index
    })
    return keyed.map(function(item) { return item.entry })
}
